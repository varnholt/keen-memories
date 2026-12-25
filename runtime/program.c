// KEEN4E.EXE is packed with LZEXE 0.91. This unpacks it and adjusts its addresses, as its own start code would do.
#include "program.h"

enum { RELOCATIONS = 0x158, IMAGE_LIMIT = 0xA0000 - LOAD_SEGMENT * 16 };

static const u8* data;
static size_t data_size, at;
static int damaged;
static u32 bits, bits_left;

static u8 next8(void)
{
   if (at < data_size) return data[at++];
   damaged = 1;
   return 0;
}

static u16 next16(void)
{
   const u8 low = next8();
   return (u16)(low | next8() << 8);
}

static u16 word_at(size_t place)
{
   at = place;
   return next16();
}

static void fill_bits(void)
{
   bits = next16();
   bits_left = 16;
}

static u32 next_bit(void)
{
   const u32 bit = bits & 1;
   bits >>= 1;
   if (!--bits_left) fill_bits();
   return bit;
}

// Returns the unpacked size, 0 for a damaged file.
static u32 unpack(u8* image)
{
   u32 size = 0;
   fill_bits();
   while (!damaged)
   {
      if (next_bit())
      {
         if (size == IMAGE_LIMIT) return 0;
         image[size++] = next8();
         continue;
      }
      u32 count, distance;
      if (!next_bit())
      {
         count = next_bit() << 1;
         count = (count | next_bit()) + 2;
         distance = 0x100u - next8();
      }
      else
      {
         const u8 low = next8(), high = next8();
         distance = 0x2000u - ((u32)(high & 0xF8) << 5 | low);
         count = (high & 7u) + 2;
         if (count == 2)
         {
            count = next8();
            if (count == 0) return damaged ? 0 : size;
            if (count == 1) continue;
            count++;
         }
      }
      if (distance > size || count > IMAGE_LIMIT - size) return 0;
      for (; count; count--, size++) image[size] = image[size - distance];
   }
   return 0;
}

// The list holds the distance from one address to the next.
static void relocate(u8* image, u32 image_size)
{
   u32 place = 0;
   while (!damaged)
   {
      u32 step = next8();
      if (!step)
      {
         step = next16();
         if (step == 1) return;
         if (step == 0)
         {
            place += 0xFFF0;
            continue;
         }
      }
      place += step;
      if (place + 1 >= image_size)
      {
         damaged = 1;
         return;
      }
      const u32 segment = (u32)(image[place] | image[place + 1] << 8) + LOAD_SEGMENT;
      image[place] = (u8)segment;
      image[place + 1] = (u8)(segment >> 8);
   }
}

int program_load(const u8* file, size_t size)
{
   data = file;
   data_size = size;
   damaged = 0;
   if (size < 0x20 || word_at(0) != 0x5A4D || word_at(0x1C) != 0x5A4C || word_at(0x1E) != 0x3139) return 0;
   const size_t unpacker = (size_t)(word_at(8) + word_at(0x16)) * 16;
   const u16 ip = word_at(unpacker), cs = next16(), sp = next16(), ss = next16(), packed_paragraphs = next16();
   if (damaged || unpacker < packed_paragraphs * (size_t)16) return 0;

   u8* const image = memory + LOAD_SEGMENT * 16;
   at = unpacker - packed_paragraphs * (size_t)16;
   const u32 image_size = unpack(image);
   if (!image_size) return 0;
   at = unpacker + RELOCATIONS;
   relocate(image, image_size);
   cpu.cs = (u16)(cs + LOAD_SEGMENT);
   cpu.ip = ip;
   cpu.ss = (u16)(ss + LOAD_SEGMENT);
   cpu.sp = sp;
   return !damaged;
}
