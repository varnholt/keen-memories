extern "C"
{
#include "inflate.h"
}
#include "game_files.h"
#include <SDL3/SDL.h>

namespace
{
struct View
{
   const Uint8* data = nullptr;
   size_t size = 0;
};

// Frees its memory by itself.
struct Bytes
{
   Uint8* data = nullptr;
   size_t size = 0;

   Bytes() = default;
   explicit Bytes(size_t count) : data(static_cast<Uint8*>(SDL_calloc(1, count + 1))), size(count) {}
   Bytes(const Bytes&) = delete;
   Bytes& operator=(const Bytes&) = delete;
   ~Bytes() { SDL_free(data); }
   View view() const { return {data, size}; }
};

constexpr size_t SIZE_LIMIT = 16 << 20;  // of a file worth looking at

struct GameFile
{
   const char* name;
   size_t size;
   const char* hash;  // SHA-256
};

// Version 1.4 EGA
constexpr GameFile GAME_FILES[] = {
   {"KEEN4E.EXE", 105108, "bdbb46746e02c0dddcba9b24fa464c26cc7e3514a3b3931267c8c17b9fb9c405"},
   {"EGAGRAPH.CK4", 520581, "9805168fb910385ad40455541cbcfa1aaa61f9d81b2504274ee0ca0ec4b71550"},
   {"GAMEMAPS.CK4", 99040, "01186f8cb99257b69a4f475186deb9ba79b872ed52378131c79c21f6344753ea"},
   {"AUDIO.CK4", 33325, "66dcf6070a4bc5c8933815b15dab7145ddcccb959f8f43af2a0449b085a04366"},
};

constexpr size_t FILE_COUNT = SDL_arraysize(GAME_FILES);
Bytes found[FILE_COUNT];

Uint32 turn(Uint32 value, int bits) { return value >> bits | value << (32 - bits); }

// Writes the hash as 64 hexadecimal digits.
void sha256(View data, char (&text)[65])
{
   static const Uint32 constants[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
      0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
      0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
      0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
      0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
      0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
   Uint32 state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

   // The data is followed by one set bit, zeros up to a full block, and its length in bits.
   Bytes padded((data.size + 9 + 63) / 64 * 64);
   SDL_memcpy(padded.data, data.data, data.size);
   padded.data[data.size] = 0x80;
   const Uint64 bit_count = static_cast<Uint64>(data.size) * 8;
   for (size_t i = 0; i < 8; i++) padded.data[padded.size - 1 - i] = static_cast<Uint8>(bit_count >> (8 * i));

   for (size_t block = 0; block < padded.size; block += 64)
   {
      Uint32 words[64];
      for (size_t i = 0; i < 16; i++)
      {
         const Uint8* in = &padded.data[block + i * 4];
         words[i] = static_cast<Uint32>(in[0]) << 24 | static_cast<Uint32>(in[1]) << 16 | static_cast<Uint32>(in[2]) << 8 | in[3];
      }
      for (size_t i = 16; i < 64; i++)
      {
         const Uint32 a = words[i - 15], b = words[i - 2];
         words[i] = words[i - 16] + (turn(a, 7) ^ turn(a, 18) ^ (a >> 3)) + words[i - 7] + (turn(b, 17) ^ turn(b, 19) ^ (b >> 10));
      }
      auto [a, b, c, d, e, f, g, h] = state;
      for (size_t i = 0; i < 64; i++)
      {
         const Uint32 first = h + (turn(e, 6) ^ turn(e, 11) ^ turn(e, 25)) + ((e & f) ^ (~e & g)) + constants[i] + words[i];
         const Uint32 second = (turn(a, 2) ^ turn(a, 13) ^ turn(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
         h = g, g = f, f = e, e = d + first, d = c, c = b, b = a, a = first + second;
      }
      const Uint32 change[8] = {a, b, c, d, e, f, g, h};
      for (int i = 0; i < 8; i++) state[i] += change[i];
   }

   for (size_t i = 0; i < 8; i++) SDL_snprintf(text + i * 8, 9, "%08x", state[i]);
}

bool is_right(const GameFile& file, View data)
{
   if (data.size != file.size) return false;
   char text[65];
   sha256(data, text);
   return !SDL_strcmp(text, file.hash);
}

// Leaves the bytes empty when the file is missing or far too large.
void read_file(const char* path, Bytes& bytes)
{
   SDL_PathInfo info;
   if (SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE && info.size <= SIZE_LIMIT)
      bytes.data = static_cast<Uint8*>(SDL_LoadFile(path, &bytes.size));
}

bool take_game_file(View data)
{
   for (size_t i = 0; i < FILE_COUNT; i++)
      if (is_right(GAME_FILES[i], data))
      {
         SDL_free(found[i].data);
         found[i].data = static_cast<Uint8*>(SDL_malloc(data.size));
         found[i].size = data.size;
         SDL_memcpy(found[i].data, data.data, data.size);
         return true;
      }
   return false;
}

// Reads little-endian numbers. Outside of the data everything is 0.
Uint32 number(View data, size_t at, size_t size)
{
   Uint32 value = 0;
   for (size_t i = 0; i < size; i++)
      if (at + i < data.size) value |= static_cast<Uint32>(data.data[at + i]) << (8 * i);
   return value;
}

bool is_zip(View data) { return number(data, 0, 4) == 0x04034B50; }

bool take_zip_entry(View zip, size_t header, size_t packed_size, size_t size, Uint32 method)
{
   if (number(zip, header, 4) != 0x04034B50) return false;
   const size_t start = header + 30 + number(zip, header + 26, 2) + number(zip, header + 28, 2);
   if (start > zip.size || packed_size > zip.size - start) return false;
   const View packed = {zip.data + start, packed_size};
   if (method == 0) return take_game_file(packed);
   if (method != 8) return false;
   Bytes data(size);
   return inflate(packed.data, packed.size, data.data, data.size) && take_game_file(data.view());
}

bool take_zip(View zip)
{
   constexpr size_t END_SIZE = 22, ENTRY_SIZE = 46;
   if (zip.size < END_SIZE) return false;
   size_t end = zip.size - END_SIZE;
   while (end && number(zip, end, 4) != 0x06054B50) end--;
   size_t entry = number(zip, end + 16, 4);
   bool any = false;
   for (Uint32 left = number(zip, end + 10, 2); left && number(zip, entry, 4) == 0x02014B50; left--)
   {
      const size_t size = number(zip, entry + 24, 4);
      if (size <= SIZE_LIMIT) any |= take_zip_entry(zip, number(zip, entry + 42, 4), number(zip, entry + 20, 4), size, number(zip, entry + 10, 2));
      entry += ENTRY_SIZE + number(zip, entry + 28, 2) + number(zip, entry + 30, 2) + number(zip, entry + 32, 2);
   }
   return any;
}

SDL_EnumerationResult SDLCALL take_if_named_right(void* any, const char* folder, const char* name)
{
   for (const GameFile& file : GAME_FILES)
      if (!SDL_strcasecmp(file.name, name))
      {
         char path[1200];
         SDL_snprintf(path, sizeof path, "%s%s", folder, name);  // the folder ends with a separator
         Bytes data;
         read_file(path, data);
         *static_cast<bool*>(any) |= take_game_file(data.view());
      }
   return SDL_ENUM_CONTINUE;
}

bool take_folder(const char* path)
{
   bool any = false;
   SDL_EnumerateDirectory(path, take_if_named_right, &any);
   return any;
}

bool take_file(const char* path)
{
   Bytes data;
   read_file(path, data);
   if (is_zip(data.view())) return take_zip(data.view());
   if (!take_game_file(data.view())) return false;
   char folder[1200];
   SDL_strlcpy(folder, path, sizeof folder);
   size_t length = SDL_strlen(folder);
   while (length && folder[length - 1] != '/' && folder[length - 1] != '\\') length--;
   folder[length] = 0;
   if (length) take_folder(folder);
   return true;
}

bool write_found_files(const char* folder)
{
   if (!SDL_CreateDirectory(folder)) return false;
   for (size_t i = 0; i < FILE_COUNT; i++)
   {
      char path[1200];
      SDL_snprintf(path, sizeof path, "%s/%s", folder, GAME_FILES[i].name);
      if (!SDL_SaveFile(path, found[i].data, found[i].size)) return false;
   }
   return true;
}
}  // namespace

bool game_files_complete(const char* folder)
{
   for (const GameFile& file : GAME_FILES)
   {
      char path[1200];
      SDL_snprintf(path, sizeof path, "%s/%s", folder, file.name);
      Bytes data;
      read_file(path, data);
      if (!is_right(file, data.view())) return false;
   }
   return true;
}

GameFiles game_files_take(const char* path, const char* folder)
{
   SDL_PathInfo info;
   const bool is_folder = SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
   if (!(is_folder ? take_folder(path) : take_file(path))) return GameFiles::NotRecognized;
   for (const Bytes& data : found)
      if (!data.data) return GameFiles::Incomplete;
   return write_found_files(folder) ? GameFiles::Complete : GameFiles::CannotWrite;
}
