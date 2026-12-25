#include "inflate.h"
#include <string.h>

enum { LONGEST_CODE = 15, MAX_SYMBOLS = 288, END_OF_BLOCK = 256 };

typedef struct
{
   const u8* in;
   u8* out;
   size_t in_size, in_at, out_size, out_at;
   u32 bits, bits_left;
   int damaged;
} Stream;

// Codes of the same length are consecutive numbers, so counting them is enough to find a symbol.
typedef struct { u16 count[LONGEST_CODE + 1], symbols[MAX_SYMBOLS]; } Codes;

static u32 next_bits(Stream* s, u32 count)
{
   while (s->bits_left < count)
   {
      if (s->in_at == s->in_size)
      {
         s->damaged = 1;
         return 0;
      }
      s->bits |= (u32)s->in[s->in_at++] << s->bits_left;
      s->bits_left += 8;
   }
   const u32 value = s->bits & ((1u << count) - 1);
   s->bits >>= count;
   s->bits_left -= count;
   return value;
}

static void make_codes(Codes* codes, const u8* lengths, int symbols)
{
   u16 next[LONGEST_CODE + 2] = {0};
   memset(codes, 0, sizeof *codes);
   for (int i = 0; i < symbols; i++) codes->count[lengths[i]]++;
   codes->count[0] = 0;
   for (int length = 1; length <= LONGEST_CODE; length++) next[length + 1] = (u16)(next[length] + codes->count[length]);
   for (int i = 0; i < symbols; i++)
      if (lengths[i]) codes->symbols[next[lengths[i]]++] = (u16)i;
}

static u32 next_symbol(Stream* s, const Codes* codes)
{
   int code = 0, first = 0, index = 0;
   for (int length = 1; length <= LONGEST_CODE && !s->damaged; length++)
   {
      code |= (int)next_bits(s, 1);
      const int count = codes->count[length];
      if (code - first < count) return codes->symbols[index + code - first];
      index += count;
      first = (first + count) << 1;
      code <<= 1;
   }
   s->damaged = 1;
   return END_OF_BLOCK;
}

static void put(Stream* s, u8 value)
{
   if (s->out_at < s->out_size)
      s->out[s->out_at++] = value;
   else
      s->damaged = 1;
}

static void copy_stored(Stream* s)
{
   s->bits = s->bits_left = 0;
   const u32 size = next_bits(s, 16), inverted = next_bits(s, 16);
   if (size != (inverted ^ 0xFFFF)) s->damaged = 1;
   for (u32 i = 0; i < size && !s->damaged; i++) put(s, (u8)next_bits(s, 8));
}

static void read_codes(Stream* s, Codes* literals, Codes* distances)
{
   static const u8 order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
   u8 lengths[MAX_SYMBOLS + 32] = {0};
   const u32 literal_count = next_bits(s, 5) + 257, distance_count = next_bits(s, 5) + 1, length_count = next_bits(s, 4) + 4;
   for (u32 i = 0; i < length_count; i++) lengths[order[i]] = (u8)next_bits(s, 3);
   Codes packing;
   make_codes(&packing, lengths, 19);
   memset(lengths, 0, sizeof lengths);
   for (u32 i = 0; i < literal_count + distance_count && !s->damaged;)
   {
      const u32 symbol = next_symbol(s, &packing);
      if (symbol < 16)
      {
         lengths[i++] = (u8)symbol;
         continue;
      }
      if (symbol == 16 && !i) s->damaged = 1;
      const u8 value = symbol == 16 && i ? lengths[i - 1] : 0;
      u32 repeat = symbol == 16 ? 3 + next_bits(s, 2) : symbol == 17 ? 3 + next_bits(s, 3) : 11 + next_bits(s, 7);
      if (i + repeat > literal_count + distance_count) s->damaged = 1, repeat = 0;
      while (repeat--) lengths[i++] = value;
   }
   if (literal_count > MAX_SYMBOLS) s->damaged = 1;
   if (s->damaged) return;
   make_codes(literals, lengths, (int)literal_count);
   make_codes(distances, lengths + literal_count, (int)distance_count);
}

static void fixed_codes(Codes* literals, Codes* distances)
{
   u8 lengths[MAX_SYMBOLS];
   for (int i = 0; i < MAX_SYMBOLS; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
   make_codes(literals, lengths, MAX_SYMBOLS);
   memset(lengths, 5, 30);
   make_codes(distances, lengths, 30);
}

static void unpack_block(Stream* s, const Codes* literals, const Codes* distances)
{
   static const u16 length_base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
   static const u8 length_bits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
   static const u16 distance_base[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
                                         6145, 8193, 12289, 16385, 24577};
   while (!s->damaged)
   {
      const u32 symbol = next_symbol(s, literals);
      if (symbol == END_OF_BLOCK) return;
      if (symbol < END_OF_BLOCK)
      {
         put(s, (u8)symbol);
         continue;
      }
      const u32 kind = symbol - 257;
      if (kind >= 29) break;
      u32 length = length_base[kind] + next_bits(s, length_bits[kind]);
      const u32 place = next_symbol(s, distances);
      if (place >= 30) break;
      const u32 distance = distance_base[place] + next_bits(s, place < 2 ? 0 : place / 2 - 1);
      if (distance > s->out_at) break;
      while (length-- && !s->damaged) put(s, s->out[s->out_at - distance]);
   }
   s->damaged = 1;
}

int inflate(const u8* packed, size_t packed_size, u8* to, size_t size)
{
   Stream s = {.in = packed, .in_size = packed_size, .out = to, .out_size = size};
   for (int last = 0; !last && !s.damaged;)
   {
      last = (int)next_bits(&s, 1);
      Codes literals, distances;
      switch (next_bits(&s, 2))
      {
         case 0: copy_stored(&s); continue;
         case 1: fixed_codes(&literals, &distances); break;
         case 2: read_codes(&s, &literals, &distances); break;
         default: s.damaged = 1;
      }
      if (!s.damaged) unpack_block(&s, &literals, &distances);
   }
   return !s.damaged && s.out_at == size;
}
