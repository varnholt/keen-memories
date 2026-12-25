#include "blend.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { ORIGINAL_COLOURS = 16, WHOLE = 16, MOST_PARTS = 3, LARGEST = 48, SQUARE = 4,
       FEWEST_DOTS = 4, EDGE_PERCENT = 26, LEAST_EVEN = 34 };

// A pattern repeats every step_x and step_y pixels. It counts once it fills a window of the given size.
typedef struct { int step_x, step_y, width, height, only_checkerboard; } Shape;
enum { DENSE_SHAPES = 2, ALL_SHAPES = 5 };
static const Shape shapes[ALL_SHAPES] = {{2, 2, 3, 3, 1}, {2, 2, 4, 4, 0}, {4, 2, 6, 4, 0}, {2, 4, 4, 6, 0}, {4, 4, 7, 7, 0}};

// How many sixteenths of each original colour a new colour holds.
typedef struct { u8 parts, colour[MOST_PARTS], amount[MOST_PARTS]; } Mixture;
static Mixture mixtures[MOST_COLOURS];
static int colours = ORIGINAL_COLOURS;

static int number_of(const Mixture* wanted)
{
   static u16 slots[MOST_COLOURS * 2];  // 0 is empty
   u32 slot = 0;
   for (int i = 0; i < MOST_PARTS; i++) slot = slot * 257 + wanted->colour[i] * 17u + wanted->amount[i];
   for (slot %= MOST_COLOURS * 2; slots[slot]; slot = (slot + 1) % (MOST_COLOURS * 2))
      if (!memcmp(&mixtures[slots[slot]], wanted, sizeof *wanted)) return slots[slot];
   if (colours == MOST_COLOURS) return wanted->colour[wanted->parts - 1];
   mixtures[colours] = *wanted;
   slots[slot] = (u16)colours;
   return colours++;
}

static int is_mixed(const u8* cell, int stride, const Shape* shape)
{
   u32 used = 0;
   for (int y = 0; y < shape->step_y; y++)
      for (int x = 0; x < shape->step_x; x++) used |= 1u << cell[y * stride + x];
   int count = 0;
   for (; used; used &= used - 1) count++;
   return count == 2 || (count == MOST_PARTS && shape->step_x * shape->step_y == 4);
}

static int repeats(const u8* at, int stride, const Shape* shape)
{
   for (int y = 0; y < shape->height; y++)
      for (int x = shape->step_x; x < shape->width; x++)
         if (at[y * stride + x] != at[y * stride + x - shape->step_x]) return 0;
   for (int y = shape->step_y; y < shape->height; y++)
      if (memcmp(at + y * stride, at + (y - shape->step_y) * stride, (size_t)shape->width)) return 0;
   return 1;
}

// Lines are drawn on purpose, they are not a mixture.
static int is_striped(const u8* cell, int stride, const Shape* shape)
{
   int same_rows = 1, same_columns = 1;
   for (int y = 0; y < shape->step_y; y++)
      for (int x = 0; x < shape->step_x; x++)
      {
         same_rows &= cell[y * stride + x] == cell[x];
         same_columns &= cell[y * stride + x] == cell[y * stride];
      }
   return same_rows || same_columns;
}

static int is_checkerboard(const u8* cell, int stride) { return cell[0] == cell[stride + 1] && cell[1] == cell[stride]; }

// Patterns that repeat exactly, also very sparse ones.
static void mark_shape(const u8* picture, int width, int height, u8* pattern, const Shape* shape)
{
   for (int y = 0; y + shape->height <= height; y++)
      for (int x = 0; x + shape->width <= width; x++)
      {
         const u8* at = picture + y * width + x;
         if (shape->only_checkerboard && !is_checkerboard(at, width)) continue;
         if (at[0] != at[shape->step_x] || at[0] != at[shape->step_y * width]) continue;
         if (!is_mixed(at, width, shape) || is_striped(at, width, shape) || !repeats(at, width, shape)) continue;
         for (int row = 0; row < shape->height; row++) memset(&pattern[(y + row) * width + x], 1, (size_t)shape->width);
      }
}

// Dots placed by hand: each stands alone, but has others of its colour around it in more than one direction.
// A dot of a thin diagonal line has them in one direction only.
static void mark_dots(const u8* picture, int width, int height, u8* pattern)
{
   u8 alone[LARGEST * LARGEST] = {0}, dots[LARGEST * LARGEST] = {0};
   for (int y = 1; y < height - 1; y++)
      for (int x = 1; x < width - 1; x++)
      {
         const u8* at = &picture[y * width + x];
         alone[y * width + x] = at[0] != at[-1] && at[0] != at[1] && at[0] != at[-width] && at[0] != at[width];
      }
   for (int y = 2; y < height - 2; y++)
      for (int x = 2; x < width - 2; x++)
      {
         const int at = y * width + x;
         if (!alone[at]) continue;
         int first_x = 0, first_y = 0;
         for (int dy = -2; dy <= 2 && !dots[at]; dy++)
            for (int dx = -2; dx <= 2; dx++)
            {
               const int other = at + dy * width + dx;
               if ((!dx && !dy) || !alone[other] || picture[other] != picture[at]) continue;
               if (!first_x && !first_y) first_x = dx, first_y = dy;
               else if (first_x * dy != first_y * dx) dots[at] = 1;
            }
      }
   // What lies between dots belongs to the pattern too.
   for (int y = 1; y < height - 1; y++)
      for (int x = 1; x < width - 1; x++)
      {
         const int at = y * width + x;
         const int beside = dots[at - 1] + dots[at + 1] + dots[at - width] + dots[at + width];
         const int diagonal = dots[at - width - 1] + dots[at - width + 1] + dots[at + width - 1] + dots[at + width + 1];
         if (dots[at] || beside >= 2 || diagonal == 4) pattern[at] = 1;
      }
}

static int is_row(const u8* at, int step, u8 colour) { return at[-step] == colour && at[0] == colour && at[step] == colour; }

// Outlines stay as they are. The plain rows between sparse dots look similar, but there the next row but one is plain too.
static int is_line(const u8* picture, int at, int along, int across)
{
   const u8 colour = picture[at];
   for (int shift = -along; shift <= along; shift += along)
   {
      const u8* middle = &picture[at + shift];
      if (is_row(middle, along, colour) && !is_row(middle - 2 * across, along, colour) && !is_row(middle + 2 * across, along, colour)) return 1;
   }
   return 0;
}

// How well a pattern fills the square: its pixels, and how many of them repeat after two steps.
static int evenness(const u8* picture, const u8* pattern, int width, int corner)
{
   int even = 0;
   for (int y = 0; y < SQUARE; y++)
      for (int x = 0; x < SQUARE; x++)
      {
         const int at = corner + y * width + x;
         even += pattern[at];
         if (x + 2 < SQUARE) even += 2 * (picture[at] == picture[at + 2]);
         if (y + 2 < SQUARE) even += 2 * (picture[at] == picture[at + 2 * width]);
      }
   return even;
}

// An edge runs through the square when its two halves are mixed differently. Dots alone do not count as edges,
// because every half of an even pattern holds the same number of them.
static int has_edge(const u8* picture, const u8* pattern, int width, int corner)
{
   for (int upright = 0; upright < 2; upright++)
   {
      int amount[2][ORIGINAL_COLOURS] = {{0}}, all[2] = {0};
      for (int y = 0; y < SQUARE; y++)
         for (int x = 0; x < SQUARE; x++)
         {
            const int at = corner + y * width + x, half = (upright ? y : x) / (SQUARE / 2);
            if (pattern[at]) amount[half][picture[at]]++, all[half]++;
         }
      if (all[0] < FEWEST_DOTS || all[1] < FEWEST_DOTS) continue;
      for (int i = 0; i < ORIGINAL_COLOURS; i++)
         if (abs(amount[0][i] * all[1] - amount[1][i] * all[0]) * 100 > EDGE_PERCENT * all[0] * all[1]) return 1;
   }
   return 0;
}

// Few steps give flat areas with hard edges, like drawn pixels.
static int nearest_step(int amount, int all)
{
   static const int steps[] = {0, 2, 4, 8, 12, 14, WHOLE};
   int best = 0;
   for (size_t i = 1; i < sizeof steps / sizeof steps[0]; i++)
      if (abs(amount * WHOLE - steps[i] * all) < abs(amount * WHOLE - steps[best] * all)) best = (int)i;
   return steps[best];
}

// Of all squares that hold the pixel, the most even one lies on the pixel's own side of any edge. Its dots give the new colour.
static u16 colour_at(const u8* picture, const u8* pattern, int width, int at)
{
   static const int order[SQUARE] = {1, 2, 0, 3};  // the pixel near the middle first
   int best = -1, corner = at;
   for (int i = 0; i < SQUARE * SQUARE; i++)
   {
      const int candidate = at - order[i / SQUARE] * width - order[i % SQUARE];
      const int even = evenness(picture, pattern, width, candidate);
      if (even > best && even >= LEAST_EVEN && !has_edge(picture, pattern, width, candidate)) best = even, corner = candidate;
   }
   if (best < 0) return picture[at];  // a drawn detail
   int amount[ORIGINAL_COLOURS] = {0}, all = 0;
   for (int y = 0; y < SQUARE; y++)
      for (int x = 0; x < SQUARE; x++)
         if (pattern[corner + y * width + x]) amount[picture[corner + y * width + x]]++, all++;

   Mixture mixture = {0};
   int first = 0, left = WHOLE;
   for (int i = 1; i < ORIGINAL_COLOURS; i++)
      if (amount[i] > amount[first]) first = i;
   for (int part = 1; part < MOST_PARTS; part++)
   {
      int next = first ? 0 : 1;
      for (int i = 0; i < ORIGINAL_COLOURS; i++)
         if (i != first && amount[i] > amount[next]) next = i;
      const int share = nearest_step(amount[next], all);
      amount[next] = 0;
      if (!share || share >= left) continue;
      left -= share;
      mixture.colour[mixture.parts] = (u8)next;
      mixture.amount[mixture.parts++] = (u8)share;
   }
   if (!mixture.parts) return picture[at];
   mixture.colour[mixture.parts] = (u8)first;
   mixture.amount[mixture.parts++] = (u8)left;
   int fits = 0;
   for (int i = 0; i < mixture.parts; i++) fits |= mixture.colour[i] == picture[at];
   return fits ? (u16)number_of(&mixture) : picture[at];
}

void blend_patterns(const u8* picture, int width, int height, u16* result)
{
   u8 pattern[LARGEST * LARGEST] = {0};
   for (int i = 0; i < DENSE_SHAPES; i++) mark_shape(picture, width, height, pattern, &shapes[i]);
   mark_dots(picture, width, height, pattern);
   for (int y = 3; y < height - 3; y++)
      for (int x = 3; x < width - 3; x++)
      {
         const int at = y * width + x;
         if (pattern[at] && (is_line(picture, at, 1, width) || is_line(picture, at, width, 1))) pattern[at] = 0;
      }
   for (int i = DENSE_SHAPES; i < ALL_SHAPES; i++) mark_shape(picture, width, height, pattern, &shapes[i]);
   for (int y = BLEND_REACH; y < height - BLEND_REACH; y++)
      for (int x = BLEND_REACH; x < width - BLEND_REACH; x++)
      {
         const int at = y * width + x;
         *result++ = pattern[at] ? colour_at(picture, pattern, width, at) : picture[at];
      }
}

// Light adds up, but the numbers of a screen colour are not amounts of light. Hence the powers.
static u32 mix(const Mixture* mixture, const u32* original)
{
   u32 mixed = 0;
   for (int shift = 0; shift < 24; shift += 8)
   {
      double light = 0;
      for (int i = 0; i < mixture->parts; i++) light += mixture->amount[i] * pow((original[mixture->colour[i]] >> shift & 0xFF) / 255.0, 2.2);
      mixed |= (u32)(pow(light / WHOLE, 1 / 2.2) * 255 + 0.5) << shift;
   }
   return mixed;
}

const u32* blend_palette(const u32 original[16])
{
   static u32 palette[MOST_COLOURS];
   static int ready;
   if (memcmp(palette, original, ORIGINAL_COLOURS * sizeof original[0]))
   {
      memcpy(palette, original, ORIGINAL_COLOURS * sizeof original[0]);
      ready = ORIGINAL_COLOURS;
   }
   if (ready < ORIGINAL_COLOURS) ready = ORIGINAL_COLOURS;
   for (; ready < colours; ready++) palette[ready] = mix(&mixtures[ready], palette);
   return palette;
}
