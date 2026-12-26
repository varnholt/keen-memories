// EGA graphics card, as far as the game uses it.
#include "machine.h"
#include "wide.h"
#include "blend.h"
#include <string.h>

static u8 plane[4][0x10000];
static u32 screen_colours[16] = {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                                 0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};
static u8 latch[4];
static u8 sequencer[8], sequencer_index;
static u8 graphics[16], graphics_index;
static u8 crtc[32], crtc_index;
static u8 attribute[32], attribute_index, attribute_expects_data;
static u8 video_mode = 3;
static u16 shown_start;
static u8 shown_pan;
static u8 text_row, text_column;

enum { START_LOW = 13 };

static const u64 frame_time = CLOCK_RATE * 449ull / 31469;  // 70.09 pictures a second
static const u64 visible_time = CLOCK_RATE * 400ull / 31469;

u8 ega_read(u32 o)
{
   for (int p = 0; p < 4; p++) latch[p] = plane[p][o];
   if (graphics[5] & 8)
   {
      u8 result = 0xFF;
      for (int p = 0; p < 4; p++)
         if (graphics[7] & (1 << p)) result &= (graphics[2] & (1 << p)) ? latch[p] : (u8)~latch[p];
      return result;
   }
   return latch[graphics[4] & 3];
}

void ega_write(u32 o, u8 value)
{
   const u8 mode = graphics[5] & 3, rotate = graphics[3] & 7;
   if (mode != 2 && rotate) value = (u8)((value >> rotate) | (value << (8 - rotate)));
   for (int p = 0; p < 4; p++)
   {
      const u8 bit = (u8)(1 << p);
      if (!(sequencer[2] & bit)) continue;
      if (mode == 1)
      {
         plane[p][o] = latch[p];
         continue;
      }
      u8 v = value, mask = graphics[8];
      if (mode == 0 && (graphics[1] & bit)) v = (graphics[0] & bit) ? 0xFF : 0;
      if (mode == 2) v = (value & bit) ? 0xFF : 0;
      if (mode == 3)
      {
         mask &= value;
         v = (graphics[0] & bit) ? 0xFF : 0;
      }
      switch ((graphics[3] >> 3) & 3)
      {
         case 1: v &= latch[p]; break;
         case 2: v |= latch[p]; break;
         case 3: v ^= latch[p]; break;
      }
      plane[p][o] = (u8)((v & mask) | (latch[p] & ~mask));
   }
}

static void set_mode(u8 mode)
{
   video_mode = mode & 0x7F;
   if (!(mode & 0x80)) memset(plane, 0, sizeof plane);
   memset(graphics, 0, sizeof graphics);
   memset(crtc, 0, sizeof crtc);
   graphics[7] = 0x0F;
   graphics[8] = 0xFF;
   sequencer[2] = 0x0F;
   crtc[0x13] = 20;
   for (int i = 0; i < 16; i++) attribute[i] = (u8)(i < 8 ? i : i + 8);
   memset(attribute + 16, 0, 16);
   memory[0x449] = video_mode;
   memory[0x44A] = mode == 0x0D ? 40 : 80;
   memory[0x463] = 0xD4;
   memory[0x464] = 0x03;
   text_row = text_column = 0;
}

void video_state(StateVisitor visit)
{
   visit(plane, sizeof plane);
   visit(latch, sizeof latch);
   visit(sequencer, sizeof sequencer);
   visit(&sequencer_index, 1);
   visit(graphics, sizeof graphics);
   visit(&graphics_index, 1);
   visit(crtc, sizeof crtc);
   visit(&crtc_index, 1);
   visit(attribute, sizeof attribute);
   visit(&attribute_index, 1);
   visit(&attribute_expects_data, 1);
   visit(&video_mode, 1);
   visit(&shown_start, sizeof shown_start);
   visit(&shown_pan, 1);
}

void video_reset(void) { set_mode(3); }

int video_bios(void)
{
   switch (cpu.a.b.h)
   {
      case 0x00: set_mode(cpu.a.b.l); return 1;
      case 0x01: return 1;
      case 0x02: text_row = cpu.d.b.h, text_column = cpu.d.b.l; return 1;
      case 0x03: cpu.d.b.h = text_row, cpu.d.b.l = text_column, cpu.c.x = 0x0607; return 1;
      case 0x05: case 0x06: case 0x07: case 0x09: case 0x0B: case 0x0E: return 1;
      case 0x08: cpu.a.x = 0x0720; return 1;
      case 0x0F:
         cpu.a.b.l = video_mode;
         cpu.a.b.h = memory[0x44A];
         cpu.b.b.h = 0;
         return 1;
      case 0x10:
         if (cpu.a.b.l == 0 && cpu.b.b.l < 32) attribute[cpu.b.b.l] = cpu.b.b.h;
         if (cpu.a.b.l == 1) attribute[17] = cpu.b.b.h;
         if (cpu.a.b.l == 2)
         {
            for (int i = 0; i < 16; i++) attribute[i] = rd8(cpu.es, (u16)(cpu.d.x + i));
            attribute[17] = rd8(cpu.es, (u16)(cpu.d.x + 16));
         }
         return 1;
      case 0x11: cpu.c.x = 16, cpu.d.b.l = 24; return 1;
      case 0x12:
         if (cpu.b.b.l == 0x10) cpu.b.x = 0x0003, cpu.c.x = 0x0009;
         return 1;
      case 0x1A: cpu.a.b.l = 0x1A, cpu.b.x = 0x0008; return 1;
   }
   return 0;
}

u64 video_next_retrace(void)
{
   const u64 start = clock_now / frame_time * frame_time + visible_time;
   return start > clock_now ? start : start + frame_time;
}

u8 video_status(void)
{
   const u64 t = clock_now % frame_time;
   const u64 line = t * 31469 / CLOCK_RATE;
   const u64 in_line = t * 31469 % CLOCK_RATE;
   const int retrace = line >= 412 && line < 414 + 12;
   const int blank = line >= 400 || in_line > CLOCK_RATE / 5 * 4;
   return (u8)((retrace ? 8 : 0) | (blank ? 1 : 0));
}

u8 video_port_in(u16 port)
{
   switch (port)
   {
      case 0x3C0: return attribute_index;
      case 0x3C1: return attribute[attribute_index & 31];
      case 0x3C4: return sequencer_index;
      case 0x3C5: return sequencer[sequencer_index & 7];
      case 0x3CE: return graphics_index;
      case 0x3CF: return graphics[graphics_index & 15];
      case 0x3D4: return crtc_index;
      case 0x3D5: return crtc[crtc_index & 31];
      case 0x3BA: return 0xFF;
      case 0x3DA: attribute_expects_data = 0; return video_status();
   }
   return 0xFF;
}

void video_port_out(u16 port, u8 value)
{
   switch (port)
   {
      case 0x3C0:
         if (attribute_expects_data)
            attribute[attribute_index & 31] = value;
         else
            attribute_index = value;
         attribute_expects_data ^= 1;
         break;
      case 0x3C4: sequencer_index = value; break;
      case 0x3C5: sequencer[sequencer_index & 7] = value; break;
      case 0x3CE: graphics_index = value; break;
      case 0x3CF: graphics[graphics_index & 15] = value; break;
      case 0x3D4: crtc_index = value; break;
      case 0x3D5:
         crtc[crtc_index & 31] = value;
         if (crtc_index == START_LOW) wide_remember_level();
         break;
   }
}

void video_latch_start(void)
{
   shown_start = (u16)(crtc[12] << 8 | crtc[13]);
   shown_pan = attribute[19] & 7;
   wide_picture_shown(clock_now);
}

void video_set_colours(const u32 colours[16]) { memcpy(screen_colours, colours, sizeof screen_colours); }

static const u32* current_palette(void)
{
   u32 colour[16];
   for (int i = 0; i < 16; i++)
   {
      const u8 a = attribute[i];
      colour[i] = screen_colours[(a & 7) | (a & 0x10 ? 8 : 0)];
   }
   return blend_palette(colour);
}

int video_draw_between(u64 time, u32* pixels)
{
   static u16 finished[WIDEST * SCREEN_HEIGHT * FINER * FINER];
   if (video_mode != 0x0D || !wide_compose_between(time, finished)) return 0;
   const u32* palette = current_palette();
   for (int i = 0; i < wide_width() * SCREEN_HEIGHT * FINER * FINER; i++) pixels[i] = palette[finished[i]];
   return 1;
}

void video_draw(u32* pixels)
{
   static u8 original[SCREEN_WIDTH * SCREEN_HEIGHT];
   static u16 finished[WIDEST * SCREEN_HEIGHT];
   u8* to = original;
   for (int y = 0; y < SCREEN_HEIGHT; y++)
      for (int x = 0; x < SCREEN_WIDTH; x++)
      {
         const int at = x + shown_pan;
         const u16 o = (u16)(shown_start + y * crtc[0x13] * 2 + at / 8);
         const int bit = 7 - at % 8;
         int c = 0;
         for (int p = 0; p < 4; p++) c |= ((plane[p][o] >> bit) & 1) << p;
         *to++ = (u8)c;
      }
   const int is_used = wide_is_used(), size = wide_width() * SCREEN_HEIGHT;
   if (is_used) wide_compose(original, finished);
   const u32* palette = current_palette();
   for (int i = 0; i < size; i++) pixels[i] = video_mode == 0x0D ? palette[is_used ? finished[i] : original[i]] : 0;
}
