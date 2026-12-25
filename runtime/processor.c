// Runs the original program directly: reads one instruction after another from memory and carries it out.
#include "machine.h"
#include "program.h"

enum { PORT_DELAY = 4 };
enum { ES, CS, SS, DS, NO_SEGMENT };

static u16* const words[8] = {&cpu.a.x, &cpu.c.x, &cpu.d.x, &cpu.b.x, &cpu.sp, &cpu.bp, &cpu.si, &cpu.di};
static u8* const bytes[8] = {&cpu.a.b.l, &cpu.c.b.l, &cpu.d.b.l, &cpu.b.b.l, &cpu.a.b.h, &cpu.c.b.h, &cpu.d.b.h, &cpu.b.b.h};
static u16* const segments[4] = {&cpu.es, &cpu.cs, &cpu.ss, &cpu.ds};

// The operand named by the byte after the instruction: a register or a place in memory.
typedef struct { int is_register, number, other; u16 segment, offset; } Place;

static int override;  // segment chosen by a prefix

static u8 next8(void) { return memory[((u32)cpu.cs << 4) + cpu.ip++]; }
static u16 next16(void)
{
   const u8 low = next8();
   return (u16)(low | next8() << 8);
}
static u16 data_segment(int usual) { return *segments[override == NO_SEGMENT ? usual : override]; }

static Place next_place(void)
{
   const u8 code = next8(), mode = code >> 6, base = code & 7;
   Place place = {mode == 3, base, (code >> 3) & 7, 0, 0};
   if (mode == 3) return place;
   int usual = DS;
   u16 offset = 0;
   switch (base)
   {
      case 0: offset = (u16)(cpu.b.x + cpu.si); break;
      case 1: offset = (u16)(cpu.b.x + cpu.di); break;
      case 2: offset = (u16)(cpu.bp + cpu.si), usual = SS; break;
      case 3: offset = (u16)(cpu.bp + cpu.di), usual = SS; break;
      case 4: offset = cpu.si; break;
      case 5: offset = cpu.di; break;
      case 6: if (mode) offset = cpu.bp, usual = SS; else offset = next16(); break;
      case 7: offset = cpu.b.x; break;
   }
   if (mode == 1) offset += (u16)(s8)next8();
   if (mode == 2) offset += next16();
   place.segment = data_segment(usual);
   place.offset = offset;
   return place;
}

static u8 get8(Place p) { return p.is_register ? *bytes[p.number] : rd8(p.segment, p.offset); }
static u16 get16(Place p) { return p.is_register ? *words[p.number] : rd16(p.segment, p.offset); }
static void put8(Place p, u8 v) { if (p.is_register) *bytes[p.number] = v; else wr8(p.segment, p.offset, v); }
static void put16(Place p, u16 v) { if (p.is_register) *words[p.number] = v; else wr16(p.segment, p.offset, v); }

enum { ADD, OR, ADC, SBB, AND, SUB, XOR, CMP };
#define ARITHMETIC(N)                                        \
   static u##N calculate##N(int kind, u##N a, u##N b)        \
   {                                                         \
      switch (kind)                                          \
      {                                                      \
         case ADD: return adc##N(a, b, 0);                   \
         case OR: return logic##N((u##N)(a | b));            \
         case ADC: return adc##N(a, b, cpu.cf);              \
         case SBB: return sbb##N(a, b, cpu.cf);              \
         case AND: return logic##N((u##N)(a & b));           \
         case XOR: return logic##N((u##N)(a ^ b));           \
         default: return sbb##N(a, b, 0);                    \
      }                                                      \
   }                                                         \
   static u##N shift##N(int kind, u##N a, u8 n)              \
   {                                                         \
      switch (kind)                                          \
      {                                                      \
         case 0: return rol##N(a, n);                        \
         case 1: return ror##N(a, n);                        \
         case 2: return rcl##N(a, n);                        \
         case 3: return rcr##N(a, n);                        \
         case 5: return shr##N(a, n);                        \
         case 7: return sar##N(a, n);                        \
         default: return shl##N(a, n);                       \
      }                                                      \
   }
ARITHMETIC(8)
ARITHMETIC(16)

static int condition(int kind)
{
   int is = 0;
   switch (kind >> 1)
   {
      case 0: is = cpu.of; break;
      case 1: is = cpu.cf; break;
      case 2: is = cpu.zf; break;
      case 3: is = cpu.cf | cpu.zf; break;
      case 4: is = cpu.sf; break;
      case 5: is = cpu.pf; break;
      case 6: is = cpu.sf != cpu.of; break;
      case 7: is = cpu.zf || cpu.sf != cpu.of; break;
   }
   return is != (kind & 1);
}

static void jump_if(int yes)
{
   const u16 distance = (u16)(s8)next8();
   if (yes) cpu.ip += distance;
}

enum { NO_REPEAT, WHILE_DIFFERENT, WHILE_EQUAL };

static void string_instruction(u8 code, int repeat)
{
   static void (*const all[])(u16) = {movs8, movs16, cmps8, cmps16, 0, 0, stos8, stos16, lods8, lods16, scas8, scas16};
   void (*const one)(u16) = all[code - 0xA4];
   const int compares = one == cmps8 || one == cmps16 || one == scas8 || one == scas16;
   const u16 segment = data_segment(DS);
   if (repeat == NO_REPEAT) one(segment);
   else if (compares) REP_WHILE(one, segment, repeat == WHILE_EQUAL)
   else REP(one, segment);
}

static void far_jump(u16 segment, u16 offset)
{
   cpu.cs = segment;
   cpu.ip = offset;
}
static void far_call(u16 segment, u16 offset)
{
   push16(cpu.cs);
   push16(cpu.ip);
   far_jump(segment, offset);
}

static void unknown(u8 code, u16 start) { fail("instruction %02x at %04x:%04x is not known", code, cpu.cs, start); }

// Multiplications, divisions and other instructions with one operand. Returns 0 after a divide error.
static int one_operand(int wide, u16 start)
{
   const Place p = next_place();
   int fine = 1;
   switch (p.other)
   {
      case 0: case 1: if (wide) logic16((u16)(get16(p) & next16())); else logic8((u8)(get8(p) & next8())); break;
      case 2: if (wide) put16(p, (u16)~get16(p)); else put8(p, (u8)~get8(p)); break;
      case 3: if (wide) put16(p, neg16(get16(p))); else put8(p, neg8(get8(p))); break;
      case 4: if (wide) mul16(get16(p)); else mul8(get8(p)); break;
      case 5: if (wide) imul16(get16(p)); else imul8(get8(p)); break;
      case 6: fine = wide ? div16(get16(p)) : div8(get8(p)); break;
      case 7: fine = wide ? idiv16(get16(p)) : idiv8(get8(p)); break;
   }
   if (fine) return 1;
   cpu.ip = start;
   raise_interrupt(0);
   return 0;
}

// Returns 1 when the program moved to another segment.
static int jumps_and_counts(u8 code, u16 start)
{
   const Place p = next_place();
   if (code == 0xFE)
   {
      if (p.other > 1) unknown(code, start);
      put8(p, p.other ? dec8(get8(p)) : inc8(get8(p)));
      return 0;
   }
   switch (p.other)
   {
      case 0: put16(p, inc16(get16(p))); return 0;
      case 1: put16(p, dec16(get16(p))); return 0;
      case 2:
      {
         const u16 target = get16(p);
         push16(cpu.ip);
         cpu.ip = target;
         return 0;
      }
      case 4: cpu.ip = get16(p); return 0;
      case 6: push16(get16(p)); return 0;
      case 3: case 5:
      {
         const u16 offset = rd16(p.segment, p.offset), segment = rd16(p.segment, (u16)(p.offset + 2));
         if (p.other == 3) far_call(segment, offset); else far_jump(segment, offset);
         return 1;
      }
   }
   unknown(code, start);
   return 1;
}

static void port_read(u16 port, int wide)
{
   clock_now += PORT_DELAY;
   cpu.a.b.l = port_in8(port);
   if (wide) cpu.a.b.h = port_in8((u16)(port + 1));
}
static void port_write(u16 port, int wide)
{
   clock_now += PORT_DELAY;
   port_out8(port, cpu.a.b.l);
   if (wide) port_out8((u16)(port + 1), cpu.a.b.h);
}

// Runs until something else is due or the program moves to another segment.
void run_segment(void)
{
   int stack_moved = 0;
   for (;;)
   {
      // Between setting the stack's segment and its offset nothing may interrupt.
      clock_now++;
      if (clock_now >= clock_event && !stack_moved) return;
      stack_moved = 0;
      override = NO_SEGMENT;
      int repeat = NO_REPEAT;
      const u16 start = cpu.ip;
      u8 code = next8();
      for (;; code = next8())
      {
         if ((code & 0xE7) == 0x26) override = (code >> 3) & 3;
         else if (code == 0xF2) repeat = WHILE_DIFFERENT;
         else if (code == 0xF3) repeat = WHILE_EQUAL;
         else break;
      }
      const int wide = code & 1;
      if (code < 0x40 && (code & 7) < 6)
      {
         const int kind = code >> 3;
         if ((code & 7) == 4) { const u8 v = calculate8(kind, cpu.a.b.l, next8()); if (kind != CMP) cpu.a.b.l = v; continue; }
         if ((code & 7) == 5) { const u16 v = calculate16(kind, cpu.a.x, next16()); if (kind != CMP) cpu.a.x = v; continue; }
         const Place p = next_place();
         const int to_register = code & 2;
         if (wide)
         {
            u16* const r = words[p.other];
            const u16 v = to_register ? calculate16(kind, *r, get16(p)) : calculate16(kind, get16(p), *r);
            if (kind != CMP) { if (to_register) *r = v; else put16(p, v); }
         }
         else
         {
            u8* const r = bytes[p.other];
            const u8 v = to_register ? calculate8(kind, *r, get8(p)) : calculate8(kind, get8(p), *r);
            if (kind != CMP) { if (to_register) *r = v; else put8(p, v); }
         }
         continue;
      }
      switch (code)
      {
         case 0x06: case 0x0E: case 0x16: case 0x1E: push16(*segments[code >> 3]); break;
         case 0x07: case 0x17: case 0x1F: *segments[code >> 3] = pop16(); stack_moved = code == 0x17; break;
         case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47: *words[code & 7] = inc16(*words[code & 7]); break;
         case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F: *words[code & 7] = dec16(*words[code & 7]); break;
         case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57: push16(*words[code & 7]); break;
         case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F: *words[code & 7] = pop16(); break;
         case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
         case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: jump_if(condition(code & 15)); break;
         case 0x80: case 0x82:
         {
            const Place p = next_place();
            const u8 number = next8(), v = calculate8(p.other, get8(p), number);
            if (p.other != CMP) put8(p, v);
            break;
         }
         case 0x81: case 0x83:
         {
            const Place p = next_place();
            const u16 number = code == 0x81 ? next16() : (u16)(s8)next8(), v = calculate16(p.other, get16(p), number);
            if (p.other != CMP) put16(p, v);
            break;
         }
         case 0x84: { const Place p = next_place(); logic8((u8)(get8(p) & *bytes[p.other])); break; }
         case 0x85: { const Place p = next_place(); logic16((u16)(get16(p) & *words[p.other])); break; }
         case 0x86: { const Place p = next_place(); const u8 v = get8(p); put8(p, *bytes[p.other]); *bytes[p.other] = v; break; }
         case 0x87: { const Place p = next_place(); const u16 v = get16(p); put16(p, *words[p.other]); *words[p.other] = v; break; }
         case 0x88: { const Place p = next_place(); put8(p, *bytes[p.other]); break; }
         case 0x89: { const Place p = next_place(); put16(p, *words[p.other]); break; }
         case 0x8A: { const Place p = next_place(); *bytes[p.other] = get8(p); break; }
         case 0x8B: { const Place p = next_place(); *words[p.other] = get16(p); break; }
         case 0x8C: { const Place p = next_place(); put16(p, *segments[p.other & 3]); break; }
         case 0x8D: { const Place p = next_place(); *words[p.other] = p.offset; break; }
         case 0x8E: { const Place p = next_place(); *segments[p.other & 3] = get16(p); stack_moved = p.other == SS; break; }
         case 0x8F: { const Place p = next_place(); put16(p, pop16()); break; }
         case 0x90: break;
         case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: { const u16 v = cpu.a.x; cpu.a.x = *words[code & 7]; *words[code & 7] = v; break; }
         case 0x98: cpu.a.x = (u16)(s8)cpu.a.b.l; break;
         case 0x99: cpu.d.x = (cpu.a.x & 0x8000) ? 0xFFFF : 0; break;
         case 0x9A: { const u16 offset = next16(), segment = next16(); far_call(segment, offset); return; }
         case 0x9C: push16(get_flags()); break;
         case 0x9D: set_flags(pop16()); break;
         case 0xA0: cpu.a.b.l = rd8(data_segment(DS), next16()); break;
         case 0xA1: cpu.a.x = rd16(data_segment(DS), next16()); break;
         case 0xA2: wr8(data_segment(DS), next16(), cpu.a.b.l); break;
         case 0xA3: wr16(data_segment(DS), next16(), cpu.a.x); break;
         case 0xA8: logic8((u8)(cpu.a.b.l & next8())); break;
         case 0xA9: logic16((u16)(cpu.a.x & next16())); break;
         case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF: string_instruction(code, repeat); break;
         case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7: *bytes[code & 7] = next8(); break;
         case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF: *words[code & 7] = next16(); break;
         case 0xC2: { const u16 extra = next16(); cpu.ip = pop16(); cpu.sp += extra; break; }
         case 0xC3: cpu.ip = pop16(); break;
         case 0xC4: case 0xC5:
         {
            const Place p = next_place();
            const u16 offset = rd16(p.segment, p.offset), segment = rd16(p.segment, (u16)(p.offset + 2));
            *words[p.other] = offset;
            *segments[code == 0xC4 ? ES : DS] = segment;
            break;
         }
         case 0xC6: { const Place p = next_place(); put8(p, next8()); break; }
         case 0xC7: { const Place p = next_place(); put16(p, next16()); break; }
         case 0xCA: { const u16 extra = next16(); cpu.ip = pop16(); cpu.cs = pop16(); cpu.sp += extra; return; }
         case 0xCB: cpu.ip = pop16(); cpu.cs = pop16(); return;
         case 0xCD: { const u8 number = next8(); raise_interrupt(number); return; }
         case 0xCF: cpu.ip = pop16(); cpu.cs = pop16(); set_flags(pop16()); return;
         case 0xC0: case 0xD0: case 0xD2:
         {
            const Place p = next_place();
            const u8 count = code == 0xC0 ? next8() : code == 0xD0 ? 1 : cpu.c.b.l;
            put8(p, shift8(p.other, get8(p), count));
            break;
         }
         case 0xC1: case 0xD1: case 0xD3:
         {
            const Place p = next_place();
            const u8 count = code == 0xC1 ? next8() : code == 0xD1 ? 1 : cpu.c.b.l;
            put16(p, shift16(p.other, get16(p), count));
            break;
         }
         case 0xE0: cpu.c.x--; jump_if(cpu.c.x && !cpu.zf); break;
         case 0xE1: cpu.c.x--; jump_if(cpu.c.x && cpu.zf); break;
         case 0xE2: cpu.c.x--; jump_if(cpu.c.x != 0); break;
         case 0xE3: jump_if(!cpu.c.x); break;
         case 0xE4: case 0xE5: port_read(next8(), wide); break;
         case 0xE6: case 0xE7: port_write(next8(), wide); break;
         case 0xE8: { const u16 distance = next16(); push16(cpu.ip); cpu.ip += distance; break; }
         case 0xE9: { const u16 distance = next16(); cpu.ip += distance; break; }
         case 0xEA: { const u16 offset = next16(), segment = next16(); far_jump(segment, offset); return; }
         case 0xEB: jump_if(1); break;
         case 0xEC: case 0xED: port_read(cpu.d.x, wide); break;
         case 0xEE: case 0xEF: port_write(cpu.d.x, wide); break;
         case 0xF5: cpu.cf ^= 1; break;
         case 0xF6: case 0xF7: if (!one_operand(wide, start)) return; break;
         case 0xF8: cpu.cf = 0; break;
         case 0xF9: cpu.cf = 1; break;
         case 0xFA: cpu.intf = 0; break;
         case 0xFB: enable_interrupts(); break;
         case 0xFC: cpu.df = 0; break;
         case 0xFD: cpu.df = 1; break;
         case 0xFE: case 0xFF: if (jumps_and_counts(code, start)) return; break;
         default: unknown(code, start);
      }
   }
}
