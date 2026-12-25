// The DOS services the game uses. Original files are only read; everything written goes to the save folder.
#include "machine.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { MAX_FILES = 20, MEMORY_TOP = 0xA000, PROGRAM_PREFIX = 0x200 };

static char game_path[512], save_path[512];
static FILE* files[MAX_FILES];
static u16 transfer_segment, transfer_offset;
static u16 program_paragraphs = MEMORY_TOP - PROGRAM_PREFIX;
int program_ended;

void (*fail_handler)(const char* message);

void fail(const char* format, ...)
{
   char message[400];
   int n = snprintf(message, sizeof message, "stopped at %04x:%04x, time %.3f s: ", cpu.cs, cpu.ip, (double)clock_now / CLOCK_RATE);
   va_list arguments;
   va_start(arguments, format);
   vsnprintf(message + n, sizeof message - (size_t)n, format, arguments);
   va_end(arguments);
   fprintf(stderr, "%s\n", message);
   fflush(stderr);
   if (fail_handler) fail_handler(message);
   exit(3);
}

void dos_start(const char* game_folder, const char* save_folder)
{
   snprintf(game_path, sizeof game_path, "%s", game_folder);
   snprintf(save_path, sizeof save_path, "%s", save_folder);
   const u32 prefix = PROGRAM_PREFIX * 16;
   memory[prefix] = 0xCD;
   memory[prefix + 1] = 0x20;
   memory[prefix + 2] = MEMORY_TOP & 0xFF;
   memory[prefix + 3] = MEMORY_TOP >> 8;
   memory[prefix + 0x2C] = 0xE0;
   memory[prefix + 0x2D] = 0x01;
   memory[prefix + 0x81] = 0x0D;
   memcpy(memory + 0x1E00, "PATH=C:\\\0\0\1\0C:\\KEEN4E.EXE", 26);
}

int dos_open_files(void)
{
   int open = 0;
   for (int h = 0; h < MAX_FILES; h++)
      if (files[h]) open |= 1 << h;
   return open;
}

void dos_state(StateVisitor visit)
{
   visit(&transfer_segment, sizeof transfer_segment);
   visit(&transfer_offset, sizeof transfer_offset);
   visit(&program_paragraphs, sizeof program_paragraphs);
   for (int h = 0; h < MAX_FILES; h++)
   {
      s32 position = files[h] ? (s32)ftell(files[h]) : 0;
      visit(&position, sizeof position);
      if (files[h]) fseek(files[h], position, SEEK_SET);
   }
}

static void error(u16 code)
{
   cpu.cf = 1;
   cpu.a.x = code;
}

// Only plain names are accepted, so the game can never leave its two folders.
static int read_name(u16 segment, u16 offset, char* name)
{
   int n = 0;
   for (char c; n < 13 && (c = (char)rd8(segment, offset++)) != 0;)
   {
      if (c == '\\' || c == '/' || c == ':') return 0;
      name[n++] = (char)toupper((unsigned char)c);
   }
   name[n] = 0;
   return n > 0 && n < 13;
}

static FILE* open_file(const char* name, int access)
{
   char path[600];
   snprintf(path, sizeof path, "%s/%s", save_path, name);
   FILE* file = fopen(path, access ? "r+b" : "rb");
   if (file || access) return file;
   snprintf(path, sizeof path, "%s/%s", game_path, name);
   return fopen(path, "rb");
}

static void keep(FILE* file)
{
   if (!file)
   {
      error(2);
      return;
   }
   for (int h = 5; h < MAX_FILES; h++)
      if (!files[h])
      {
         files[h] = file;
         cpu.a.x = (u16)h;
         return;
      }
   fclose(file);
   error(4);
}

void dos_interrupt(void)
{
   char name[16], path[600];
   const u16 h = cpu.b.x;
   FILE* file = h < MAX_FILES ? files[h] : NULL;
   cpu.cf = 0;
   switch (cpu.a.b.h)
   {
      case 0x02: putchar(cpu.d.b.l); break;
      case 0x09:
         for (u16 o = cpu.d.x; rd8(cpu.ds, o) != '$'; o++) putchar(rd8(cpu.ds, o));
         break;
      case 0x0B: cpu.a.b.l = 0; break;
      case 0x19: cpu.a.b.l = 2; break;
      case 0x1A: transfer_segment = cpu.ds, transfer_offset = cpu.d.x; break;
      case 0x25: wr16(0, cpu.a.b.l * 4, cpu.d.x), wr16(0, cpu.a.b.l * 4 + 2, cpu.ds); break;
      case 0x2A: cpu.c.x = 1991, cpu.d.x = 0x0C0F, cpu.a.b.l = 0; break;
      case 0x2C:
      {
         const u64 t = clock_now * 100 / CLOCK_RATE;
         cpu.c.x = 0x0C00 + (u16)(t / 6000 % 60);
         cpu.d.x = (u16)((t / 100 % 60) << 8 | t % 100);
         break;
      }
      case 0x2F: cpu.es = transfer_segment, cpu.b.x = transfer_offset; break;
      case 0x30: cpu.a.x = 0x0005, cpu.b.x = cpu.c.x = 0; break;
      case 0x33: cpu.d.b.l = 0; break;
      case 0x35: cpu.b.x = rd16(0, cpu.a.b.l * 4), cpu.es = rd16(0, cpu.a.b.l * 4 + 2); break;
      case 0x36: cpu.a.x = 8, cpu.b.x = cpu.d.x = 0x7FFF, cpu.c.x = 512; break;
      case 0x3C:
         if (!read_name(cpu.ds, cpu.d.x, name)) { error(3); break; }
         snprintf(path, sizeof path, "%s/%s", save_path, name);
         keep(fopen(path, "w+b"));
         break;
      case 0x3D:
         if (!read_name(cpu.ds, cpu.d.x, name)) { error(2); break; }
         keep(open_file(name, cpu.a.b.l & 3));
         break;
      case 0x3E:
         if (file) fclose(file), files[h] = NULL;
         else if (h > 4) error(6);
         break;
      case 0x3F:
      {
         if (!file) { error(6); break; }
         u16 n = 0;
         for (int c; n < cpu.c.x && (c = fgetc(file)) != EOF; n++) wr8(cpu.ds, (u16)(cpu.d.x + n), (u8)c);
         cpu.a.x = n;
         clock_now += n;
         break;
      }
      case 0x40:
         if (h < 5)
            for (u16 n = 0; n < cpu.c.x; n++) putchar(rd8(cpu.ds, (u16)(cpu.d.x + n)));
         else if (file)
            for (u16 n = 0; n < cpu.c.x; n++) fputc(rd8(cpu.ds, (u16)(cpu.d.x + n)), file);
         else { error(6); break; }
         cpu.a.x = cpu.c.x;
         break;
      case 0x41:
         if (!read_name(cpu.ds, cpu.d.x, name)) { error(2); break; }
         snprintf(path, sizeof path, "%s/%s", save_path, name);
         if (remove(path)) error(2);
         break;
      case 0x42:
         if (!file || fseek(file, (long)(((u32)cpu.c.x << 16) | cpu.d.x), cpu.a.b.l)) { error(6); break; }
         {
            const u32 at = (u32)ftell(file);
            cpu.a.x = (u16)at, cpu.d.x = (u16)(at >> 16);
         }
         break;
      case 0x43:
         if (!read_name(cpu.ds, cpu.d.x, name) || !(file = open_file(name, 0))) { error(2); break; }
         fclose(file);
         cpu.c.x = 0x20;
         break;
      case 0x44: cpu.d.x = h < 5 ? 0x80D3 : 0x0002; break;
      case 0x47: wr8(cpu.ds, cpu.si, 0); break;
      case 0x48: error(8), cpu.b.x = (u16)(MEMORY_TOP - PROGRAM_PREFIX - program_paragraphs); break;
      case 0x49: break;
      case 0x4A:
         if (cpu.es == PROGRAM_PREFIX && cpu.b.x > MEMORY_TOP - PROGRAM_PREFIX) error(8), cpu.b.x = MEMORY_TOP - PROGRAM_PREFIX;
         else program_paragraphs = cpu.b.x;
         break;
      case 0x4C: program_ended = 1; break;
      case 0x4E: case 0x4F: error(18); break;
      case 0x57: cpu.c.x = cpu.d.x = 0; break;
      case 0x59: cpu.a.x = 2, cpu.b.x = cpu.c.x = 0; break;
      default: fail("DOS service %02x is not implemented", cpu.a.b.h);
   }
}
