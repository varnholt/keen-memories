// 8086 state, memory access and instruction semantics used by processor.c.
#pragma once
#include <stdint.h>
#include <stdlib.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;

typedef union
{
   u16 x;
   struct
   {
      u8 l, h;
   } b;
} Reg;

typedef struct
{
   Reg a, c, d, b;
   u16 sp, bp, si, di;
   u16 cs, ds, es, ss, ip;
   u8 cf, zf, sf, of, pf, df, intf;
} Cpu;

extern Cpu cpu;
extern u8 memory[0x110000];
extern u64 clock_now;    // virtual time, in instructions
extern u64 clock_event;  // next moment the machine needs attention

u8 ega_read(u32 offset);
void ega_write(u32 offset, u8 value);
u8 port_in8(u16 port);
void port_out8(u16 port, u8 value);
void run_segment(void);  // runs code in cpu.cs until it leaves the segment

static inline u8 rd8(u16 s, u16 o)
{
   const u32 a = s * 16u + o;
   return ((a >> 16) == 0xA) ? ega_read(a & 0xFFFF) : memory[a];
}
static inline void wr8(u16 s, u16 o, u8 v)
{
   const u32 a = s * 16u + o;
   if ((a >> 16) == 0xA)
      ega_write(a & 0xFFFF, v);
   else if (a < 0xF0000)
      memory[a] = v;
}
static inline u16 rd16(u16 s, u16 o)
{
   const u16 low = rd8(s, o);
   return (u16)(low | (rd8(s, (u16)(o + 1)) << 8));
}
static inline void wr16(u16 s, u16 o, u16 v)
{
   wr8(s, o, (u8)v);
   wr8(s, (u16)(o + 1), (u8)(v >> 8));
}
static inline void push16(u16 v)
{
   cpu.sp -= 2;
   wr16(cpu.ss, cpu.sp, v);
}
static inline u16 pop16(void)
{
   const u16 v = rd16(cpu.ss, cpu.sp);
   cpu.sp += 2;
   return v;
}

static inline u8 parity(u8 v)
{
   v ^= v >> 4;
   v ^= v >> 2;
   v ^= v >> 1;
   return !(v & 1);
}

#define SEMANTICS(N, U, S, W, TOP)                                                            \
   static inline U szp##N(U r)                                                                \
   {                                                                                          \
      cpu.zf = (r == 0);                                                                      \
      cpu.sf = (r >> (N - 1)) & 1;                                                            \
      cpu.pf = parity((u8)r);                                                                 \
      return r;                                                                               \
   }                                                                                          \
   static inline U logic##N(U r)                                                              \
   {                                                                                          \
      cpu.cf = cpu.of = 0;                                                                    \
      return szp##N(r);                                                                       \
   }                                                                                          \
   static inline U adc##N(U a, U b, u8 c)                                                     \
   {                                                                                          \
      const u32 r = (u32)a + b + c;                                                           \
      cpu.cf = (r >> N) & 1;                                                                  \
      cpu.of = (((a ^ r) & (b ^ r)) >> (N - 1)) & 1;                                          \
      return szp##N((U)r);                                                                    \
   }                                                                                          \
   static inline U sbb##N(U a, U b, u8 c)                                                     \
   {                                                                                          \
      const u32 r = (u32)a - b - c;                                                           \
      cpu.cf = (r >> N) & 1;                                                                  \
      cpu.of = (((a ^ b) & (a ^ r)) >> (N - 1)) & 1;                                          \
      return szp##N((U)r);                                                                    \
   }                                                                                          \
   static inline U inc##N(U a)                                                                \
   {                                                                                          \
      cpu.of = (a == (U)(TOP - 1));                                                           \
      return szp##N((U)(a + 1));                                                              \
   }                                                                                          \
   static inline U dec##N(U a)                                                                \
   {                                                                                          \
      cpu.of = (a == (U)TOP);                                                                 \
      return szp##N((U)(a - 1));                                                              \
   }                                                                                          \
   static inline U neg##N(U a)                                                                \
   {                                                                                          \
      cpu.cf = (a != 0);                                                                      \
      cpu.of = (a == (U)TOP);                                                                 \
      return szp##N((U)(0 - a));                                                              \
   }                                                                                          \
   static inline U shl##N(U a, u8 n)                                                          \
   {                                                                                          \
      n &= 31;                                                                                \
      if (!n) return a;                                                                       \
      const u64 r = (u64)a << n;                                                              \
      cpu.cf = (r >> N) & 1;                                                                  \
      cpu.of = ((r >> (N - 1)) & 1) ^ cpu.cf;                                                 \
      return szp##N((U)r);                                                                    \
   }                                                                                          \
   static inline U shr##N(U a, u8 n)                                                          \
   {                                                                                          \
      n &= 31;                                                                                \
      if (!n) return a;                                                                       \
      cpu.cf = ((u32)a >> (n - 1)) & 1;                                                       \
      cpu.of = (a >> (N - 1)) & 1;                                                            \
      return szp##N((U)((u32)a >> n));                                                        \
   }                                                                                          \
   static inline U sar##N(U a, u8 n)                                                          \
   {                                                                                          \
      n &= 31;                                                                                \
      if (!n) return a;                                                                       \
      cpu.cf = ((s32)(S)a >> (n - 1)) & 1;                                                    \
      cpu.of = 0;                                                                             \
      return szp##N((U)((s32)(S)a >> n));                                                     \
   }                                                                                          \
   static inline U rol##N(U a, u8 n)                                                          \
   {                                                                                          \
      n &= 31;                                                                                \
      if (!n) return a;                                                                       \
      n &= N - 1;                                                                             \
      const U r = (U)(((u32)a << n) | ((u32)a >> ((N - n) & (N - 1))));                       \
      cpu.cf = r & 1;                                                                         \
      cpu.of = ((r >> (N - 1)) & 1) ^ cpu.cf;                                                 \
      return r;                                                                               \
   }                                                                                          \
   static inline U ror##N(U a, u8 n)                                                          \
   {                                                                                          \
      n &= 31;                                                                                \
      if (!n) return a;                                                                       \
      n &= N - 1;                                                                             \
      const U r = (U)(((u32)a >> n) | ((u32)a << ((N - n) & (N - 1))));                       \
      cpu.cf = (r >> (N - 1)) & 1;                                                            \
      cpu.of = ((r >> (N - 1)) ^ (r >> (N - 2))) & 1;                                         \
      return r;                                                                               \
   }                                                                                          \
   static inline U rcl##N(U a, u8 n)                                                          \
   {                                                                                          \
      for (n = (n & 31) % (N + 1); n; n--)                                                    \
      {                                                                                       \
         const u8 out = (a >> (N - 1)) & 1;                                                   \
         a = (U)((a << 1) | cpu.cf);                                                          \
         cpu.cf = out;                                                                        \
         cpu.of = ((a >> (N - 1)) & 1) ^ out;                                                 \
      }                                                                                       \
      return a;                                                                               \
   }                                                                                          \
   static inline U rcr##N(U a, u8 n)                                                          \
   {                                                                                          \
      for (n = (n & 31) % (N + 1); n; n--)                                                    \
      {                                                                                       \
         const u8 out = a & 1;                                                                \
         a = (U)((a >> 1) | (cpu.cf << (N - 1)));                                             \
         cpu.cf = out;                                                                        \
         cpu.of = ((a >> (N - 1)) ^ (a >> (N - 2))) & 1;                                      \
      }                                                                                       \
      return a;                                                                               \
   }

SEMANTICS(8, u8, s8, u16, 0x80)
SEMANTICS(16, u16, s16, u32, 0x8000)

static inline void mul8(u8 v)
{
   cpu.a.x = (u16)(cpu.a.b.l * v);
   cpu.cf = cpu.of = cpu.a.b.h != 0;
}
static inline void mul16(u16 v)
{
   const u32 r = (u32)cpu.a.x * v;
   cpu.a.x = (u16)r;
   cpu.d.x = (u16)(r >> 16);
   cpu.cf = cpu.of = cpu.d.x != 0;
}
static inline void imul8(u8 v)
{
   const s32 r = (s8)cpu.a.b.l * (s8)v;
   cpu.a.x = (u16)r;
   cpu.cf = cpu.of = r != (s8)r;
}
static inline void imul16(u16 v)
{
   const s32 r = (s32)(s16)cpu.a.x * (s16)v;
   cpu.a.x = (u16)r;
   cpu.d.x = (u16)((u32)r >> 16);
   cpu.cf = cpu.of = r != (s16)r;
}
// Divisions return 0 when the processor would raise a divide error.
static inline int div8(u8 v)
{
   if (!v || cpu.a.x / v > 0xFF) return 0;
   const u16 n = cpu.a.x;
   cpu.a.b.l = (u8)(n / v);
   cpu.a.b.h = (u8)(n % v);
   return 1;
}
static inline int div16(u16 v)
{
   const u32 n = ((u32)cpu.d.x << 16) | cpu.a.x;
   if (!v || n / v > 0xFFFF) return 0;
   cpu.a.x = (u16)(n / v);
   cpu.d.x = (u16)(n % v);
   return 1;
}
static inline int idiv8(u8 v)
{
   const s32 n = (s16)cpu.a.x, d = (s8)v;
   if (!d || n / d > 127 || n / d < -128) return 0;
   cpu.a.b.l = (u8)(n / d);
   cpu.a.b.h = (u8)(n % d);
   return 1;
}
static inline int idiv16(u16 v)
{
   const int64_t n = (s32)(((u32)cpu.d.x << 16) | cpu.a.x), d = (s16)v;
   if (!d || n / d > 32767 || n / d < -32768) return 0;
   cpu.a.x = (u16)(n / d);
   cpu.d.x = (u16)(n % d);
   return 1;
}

static inline u16 get_flags(void)
{
   return (u16)(0xF002 | cpu.cf | cpu.pf << 2 | cpu.zf << 6 | cpu.sf << 7 | cpu.intf << 9 | cpu.df << 10 | cpu.of << 11);
}
static inline void set_flags(u16 f)
{
   cpu.cf = f & 1;
   cpu.pf = (f >> 2) & 1;
   cpu.zf = (f >> 6) & 1;
   cpu.sf = (f >> 7) & 1;
   cpu.intf = (f >> 9) & 1;
   cpu.df = (f >> 10) & 1;
   cpu.of = (f >> 11) & 1;
   if (cpu.intf) clock_event = 0;  // an interrupt may have been waiting
}
static inline void enable_interrupts(void)
{
   cpu.intf = 1;
   clock_event = 0;
}
static inline void raise_interrupt(u8 n)
{
   push16(get_flags());
   push16(cpu.cs);
   push16(cpu.ip);
   cpu.intf = 0;
   cpu.ip = rd16(0, (u16)(n * 4));
   cpu.cs = rd16(0, (u16)(n * 4 + 2));
}

#define STEP(n) ((u16)(cpu.df ? -(n) : (n)))
static inline void movs8(u16 s)
{
   wr8(cpu.es, cpu.di, rd8(s, cpu.si));
   cpu.si += STEP(1);
   cpu.di += STEP(1);
}
static inline void movs16(u16 s)
{
   wr16(cpu.es, cpu.di, rd16(s, cpu.si));
   cpu.si += STEP(2);
   cpu.di += STEP(2);
}
static inline void stos8(u16 s)
{
   (void)s;
   wr8(cpu.es, cpu.di, cpu.a.b.l);
   cpu.di += STEP(1);
}
static inline void stos16(u16 s)
{
   (void)s;
   wr16(cpu.es, cpu.di, cpu.a.x);
   cpu.di += STEP(2);
}
static inline void lods8(u16 s)
{
   cpu.a.b.l = rd8(s, cpu.si);
   cpu.si += STEP(1);
}
static inline void lods16(u16 s)
{
   cpu.a.x = rd16(s, cpu.si);
   cpu.si += STEP(2);
}
static inline void scas8(u16 s)
{
   (void)s;
   sbb8(cpu.a.b.l, rd8(cpu.es, cpu.di), 0);
   cpu.di += STEP(1);
}
static inline void scas16(u16 s)
{
   (void)s;
   sbb16(cpu.a.x, rd16(cpu.es, cpu.di), 0);
   cpu.di += STEP(2);
}
static inline void cmps8(u16 s)
{
   sbb8(rd8(s, cpu.si), rd8(cpu.es, cpu.di), 0);
   cpu.si += STEP(1);
   cpu.di += STEP(1);
}
static inline void cmps16(u16 s)
{
   sbb16(rd16(s, cpu.si), rd16(cpu.es, cpu.di), 0);
   cpu.si += STEP(2);
   cpu.di += STEP(2);
}
#define REP(op, s) for (; cpu.c.x; cpu.c.x--, clock_now++) op(s)
#define REP_WHILE(op, s, z) \
   while (cpu.c.x)          \
   {                        \
      op(s);                \
      cpu.c.x--;            \
      clock_now++;          \
      if (cpu.zf != (z)) break; \
   }
