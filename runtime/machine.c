// Clock, interrupts, keyboard, sound ports and the main loop around the original program.
#include "machine.h"
#include "program.h"
#include "wide.h"
#include <stdio.h>
#include <string.h>

enum { BIOS_SEGMENT = 0xF000, TIMER_BASE = 1193182 };

Cpu cpu;
u8 memory[0x110000];
u64 clock_now, clock_event;

static MachineCallbacks out;
static u32 pixels[WIDEST * SCREEN_HEIGHT];
static u64 next_retrace, next_timer;
static u32 timer_divisor = 65536, speaker_divisor = 65536;
static u8 timer_latch, timer_high, timer_channel, port_61;
static u8 pending;  // interrupt requests: bit 0 timer, bit 1 keyboard
static u8 keys[64], key_first, key_count, key_now;
static u8 adlib_index, adlib_status;
static u64 adlib_timer;
static int frame_done;

static u64 timer_period(void) { return (u64)timer_divisor * CLOCK_RATE / TIMER_BASE; }

static void speaker_changed(void)
{
   if (out.speaker) out.speaker(clock_now, (port_61 & 3) == 3 ? TIMER_BASE / speaker_divisor : 0);
}

u8 port_in8(u16 port)
{
   if (port >= 0x3B0 && port < 0x3E0) return video_port_in(port);
   switch (port)
   {
      case 0x21: return 0;
      case 0x40:
      {
         const u64 left = next_timer > clock_now ? next_timer - clock_now : 0;
         const u16 count = (u16)(left * TIMER_BASE / CLOCK_RATE);
         timer_high ^= 1;
         return (u8)(timer_high ? count : count >> 8);
      }
      case 0x60: return key_now;
      case 0x61: return port_61;
      case 0x388: return (u8)(adlib_timer && clock_now >= adlib_timer ? adlib_status : 0);
   }
   return 0xFF;
}

void port_out8(u16 port, u8 value)
{
   if (port >= 0x3B0 && port < 0x3E0)
   {
      video_port_out(port, value);
      return;
   }
   switch (port)
   {
      case 0x43:
         timer_channel = value >> 6;
         timer_high = 0;
         break;
      case 0x40: case 0x42:
      {
         if (!timer_high)
         {
            timer_latch = value;
            timer_high = 1;
            break;
         }
         timer_high = 0;
         const u32 divisor = (u32)(value << 8 | timer_latch);
         if (port == 0x40)
         {
            timer_divisor = divisor ? divisor : 65536;
            next_timer = clock_now + timer_period();
            clock_event = 0;
         }
         else
         {
            speaker_divisor = divisor ? divisor : 65536;
            speaker_changed();
         }
         break;
      }
      case 0x61:
      {
         const u8 changed = port_61 ^ value;
         port_61 = value;
         if (changed & 3) speaker_changed();
         break;
      }
      case 0x388: adlib_index = value; break;
      case 0x389:
         if (adlib_index == 4)
         {
            if (value & 0x80) adlib_timer = 0;
            else if (value & 1) adlib_timer = clock_now + CLOCK_RATE / 12500, adlib_status = 0xC0;
            else if (value & 2) adlib_timer = clock_now + CLOCK_RATE / 3125, adlib_status = 0xA0;
         }
         if (out.adlib) out.adlib(clock_now, adlib_index, value);
         break;
   }
}

// Default interrupt handlers: vector n points to F000:n, which lands here.
static void bios(void)
{
   const u16 number = cpu.ip;
   const u8 interrupts = cpu.intf;
   switch (number)
   {
      case 0x08: (*(u32*)(memory + 0x46C))++; break;
      case 0x09: break;
      case 0x10:
         if (!video_bios()) fail("video service %02x is not implemented", cpu.a.b.h);
         break;
      case 0x11: cpu.a.x = 0x0021; break;
      case 0x15: cpu.cf = 1; break;
      case 0x16: cpu.zf = 1, cpu.a.x = 0; break;
      case 0x1A: cpu.a.b.l = 0, cpu.c.x = rd16(0x40, 0x6E), cpu.d.x = rd16(0x40, 0x6C); break;
      case 0x21: dos_interrupt(); break;
      case 0x2F: cpu.a.b.l = 0; break;
      case 0x33: cpu.a.x = 0; break;
      case 0x67: cpu.a.b.h = 0x84; break;
      default: fail("interrupt %02x is not implemented", number);
   }
   cpu.intf = interrupts;
   const u16 flags = get_flags();
   cpu.ip = pop16();
   cpu.cs = pop16();
   const u16 before = pop16();
   set_flags((u16)((number >= 0x10 ? flags & 0x0DFF : before & 0x0DFF) | (before & 0x0200)));
}

static void handle_events(void)
{
   if (clock_now >= next_retrace)
   {
      video_latch_start();
      video_draw(pixels);
      next_retrace = video_next_retrace();
      frame_done = 1;
   }
   if (clock_now >= next_timer)
   {
      pending |= 1;
      next_timer += timer_period();
      if (next_timer <= clock_now) next_timer = clock_now + timer_period();
   }
   if (key_count) pending |= 2;
   if (cpu.intf && pending)
   {
      if (pending & 1)
      {
         pending &= ~1;
         raise_interrupt(8);
      }
      else
      {
         pending &= ~2;
         key_now = keys[key_first];
         key_first = (key_first + 1) % 64;
         key_count--;
         raise_interrupt(9);
      }
   }
   clock_event = next_retrace < next_timer ? next_retrace : next_timer;
}

void machine_key(u8 scan_code)
{
   if (key_count < 64) keys[(key_first + key_count++) % 64] = scan_code;
}

static void visit_machine(StateVisitor visit)
{
   visit(&cpu, sizeof cpu);
   visit(memory, sizeof memory);
   visit(&clock_now, sizeof clock_now);
   visit(&next_retrace, sizeof next_retrace);
   visit(&next_timer, sizeof next_timer);
   visit(&timer_divisor, sizeof timer_divisor);
   visit(&speaker_divisor, sizeof speaker_divisor);
   visit(&timer_latch, 1);
   visit(&timer_high, 1);
   visit(&timer_channel, 1);
   visit(&port_61, 1);
   visit(&pending, 1);
   visit(&adlib_index, 1);
   visit(&adlib_status, 1);
   visit(&adlib_timer, sizeof adlib_timer);
   video_state(visit);
   dos_state(visit);
}

static u8* state_at;
static size_t state_size;
static void count(void* data, size_t size) { (void)data, state_size += size; }
static void store(void* data, size_t size) { memcpy(state_at, data, size), state_at += size; }
static void restore(void* data, size_t size) { memcpy(data, state_at, size), state_at += size; }

size_t machine_state_size(void)
{
   state_size = sizeof(int);
   visit_machine(count);
   return state_size;
}

void machine_save_state(u8* to)
{
   const int open = dos_open_files();
   memcpy(to, &open, sizeof open);
   state_at = to + sizeof open;
   visit_machine(store);
}

int machine_load_state(const u8* from)
{
   int open;
   memcpy(&open, from, sizeof open);
   if (open != dos_open_files()) return 0;
   state_at = (u8*)from + sizeof open;
   visit_machine(restore);
   wide_remember_level();
   wide_picture_shown(clock_now);
   key_count = 0;
   clock_event = 0;
   return 1;
}

static void load_program(const char* game_folder)
{
   static u8 program[0x20000];
   char path[600];
   snprintf(path, sizeof path, "%s/KEEN4E.EXE", game_folder);
   FILE* file = fopen(path, "rb");
   if (!file) fail("cannot read %s", path);
   const size_t size = fread(program, 1, sizeof program, file);
   fclose(file);
   if (!program_load(program, size)) fail("%s is damaged", path);
}

void machine_start(const char* game_folder, const char* save_folder, MachineCallbacks callbacks)
{
   out = callbacks;
   load_program(game_folder);
   for (u16 n = 0; n < 256; n++) wr16(0, n * 4, n), wr16(0, n * 4 + 2, BIOS_SEGMENT);
   memory[0x410] = 0x21;
   memory[0x413] = 0x80;
   memory[0x414] = 0x02;
   memory[0xFFFFE] = 0xFC;
   video_reset();
   dos_start(game_folder, save_folder);
   cpu.ds = cpu.es = LOAD_SEGMENT - 0x10;
   cpu.intf = 1;
   next_timer = timer_period();
   next_retrace = video_next_retrace();
}

int machine_run_frame(void)
{
   frame_done = 0;
   while (!frame_done && !program_ended)
   {
      if (clock_now >= clock_event) handle_events();
      if (cpu.cs == BIOS_SEGMENT)
         bios();
      else
         run_segment();
   }
   if (frame_done && out.frame) out.frame(pixels, wide_width());
   return !program_ended;
}
