#include "blend.h"
#include <math.h>
#include <stdatomic.h>
#include <string.h>

enum { ORIGINAL_COLOURS = 16, WHOLE = 8, MOST_PARTS = 3, LARGEST = 48, SQUARE = 4, PAIR = 2,
       REACH = 4, ROUNDS = 2, FIRST_MARGIN = BLEND_REACH - ROUNDS * REACH };

// How many eighths of each original colour a new colour holds, the largest part first.
typedef struct { u8 parts, colour[MOST_PARTS], amount[MOST_PARTS]; } Mixture;
static Mixture mixtures[MOST_COLOURS];
static atomic_int colours = ORIGINAL_COLOURS;  // the worker adds new ones while the picture is drawn

typedef struct { float red, green, blue; } Light;
typedef struct { float amount[ORIGINAL_COLOURS]; } Mix;  // by position in the list of used colours

// A look with more shades than EGA had. It also decides which mixtures count as similar, whatever colours the player chose.
static const u8 reference[ORIGINAL_COLOURS][3] = {
   {8, 6, 14}, {22, 40, 124}, {36, 140, 44}, {24, 132, 150}, {158, 34, 26}, {146, 40, 136}, {186, 110, 42}, {176, 168, 158},
   {88, 82, 86}, {84, 122, 224}, {136, 218, 72}, {112, 208, 246}, {242, 116, 76}, {238, 108, 220}, {252, 216, 84}, {252, 250, 240}};

// The average of two screen colours is often dull. These are chosen colours for equal parts of both.
typedef struct { u8 first, second, light[3]; } Halfway;
static const Halfway halfway[] = {
   {2, 8, {40, 102, 54}}, {6, 8, {140, 86, 46}}, {0, 6, {94, 48, 24}}, {0, 8, {42, 38, 48}}, {7, 8, {130, 122, 120}},
   {2, 10, {82, 182, 54}}, {0, 1, {12, 18, 64}}, {1, 9, {48, 78, 176}}, {4, 6, {184, 74, 32}}, {0, 4, {84, 18, 22}},
   {0, 2, {22, 86, 34}}, {0, 9, {38, 56, 128}}, {4, 8, {122, 52, 48}}, {0, 7, {84, 78, 84}}, {7, 15, {216, 210, 200}},
   {8, 15, {170, 164, 162}}, {2, 6, {110, 126, 42}}, {6, 14, {228, 168, 62}}, {4, 14, {214, 120, 48}},
   {3, 5, {70, 72, 150}}, {11, 13, {186, 176, 248}}};
enum { HALFWAYS = sizeof halfway / sizeof halfway[0] };

// What a pixel is: part of a dot pattern, part of the drawing, a black line or another fixed pixel that no colour is mixed
// across, or a pebble, that is a single dot on a plain area.
enum { DOTTED, DRAWN, FIXED, PEBBLE };

typedef struct
{
   const u8* picture;
   int width, height, used, halfways;
   const Halfway* between[HALFWAYS];  // those of the used colours
   u8 colour[ORIGINAL_COLOURS], position[ORIGINAL_COLOURS];  // the colours that occur, and where each is in that list
   u8 kind[LARGEST * LARGEST], lavender[LARGEST * LARGEST];
   Mix mix[LARGEST * LARGEST];
   Light look[LARGEST * LARGEST];
} Work;

static float squared(float x) { return x * x; }
static float difference(Light a, Light b) { return squared(a.red - b.red) + squared(a.green - b.green) + squared(a.blue - b.blue); }

static int number_of(const Mixture* wanted)
{
   static u16 slots[MOST_COLOURS * 2];  // 0 is empty
   u32 slot = 0;
   for (int i = 0; i < MOST_PARTS; i++) slot = slot * 257 + wanted->colour[i] * 17u + wanted->amount[i];
   for (slot %= MOST_COLOURS * 2; slots[slot]; slot = (slot + 1) % (MOST_COLOURS * 2))
      if (!memcmp(&mixtures[slots[slot]], wanted, sizeof *wanted)) return slots[slot];
   if (colours == MOST_COLOURS) return wanted->colour[0];
   mixtures[colours] = *wanted;
   slots[slot] = (u16)colours;
   return colours++;
}

static void find_used_colours(Work* work)
{
   int is_used[ORIGINAL_COLOURS] = {0};
   for (int i = 0; i < work->width * work->height; i++) is_used[work->picture[i]] = 1;
   for (int i = 0; i < ORIGINAL_COLOURS; i++)
      if (is_used[i]) work->position[i] = (u8)work->used, work->colour[work->used++] = (u8)i;
   for (int i = 0; i < HALFWAYS; i++)
      if (is_used[halfway[i].first] && is_used[halfway[i].second]) work->between[work->halfways++] = &halfway[i];
}

static int fills_square(const u8* at, int width)
{
   for (int y = -1; y <= 0; y++)
      for (int x = -1; x <= 0; x++)
      {
         const u8* corner = at + y * width + x;
         if (corner[0] == *at && corner[1] == *at && corner[width] == *at && corner[width + 1] == *at) return 1;
      }
   return 0;
}

enum { DIRECTIONS = 8, LINE_LENGTH = 6, LIGHT_CYAN = 11, LIGHT_MAGENTA = 13 };
static const int step_x[DIRECTIONS] = {1, 1, 0, -1, -1, -1, 0, 1}, step_y[DIRECTIONS] = {0, 1, 1, 1, 0, -1, -1, -1};

static int is_thin(const u8* at, int width)
{
   int same = 0;
   for (int i = 0; i < DIRECTIONS; i++) same += at[step_y[i] * width + step_x[i]] == *at;
   return same <= 2;
}

// Follows a line for a few pixels as long as it does not turn sharply. In a dot pattern every way turns or branches.
static int follow(const u8* at, int width, int direction)
{
   int length = 0;
   while (length < LINE_LENGTH - 1)
   {
      static const int turns[] = {0, 1, DIRECTIONS - 1};
      int next = -1;
      for (int i = 0; i < 3 && next < 0; i++)
      {
         const int candidate = (direction + turns[i]) % DIRECTIONS;
         if (at[step_y[candidate] * width + step_x[candidate]] == *at) next = candidate;
      }
      if (next < 0) break;
      at += step_y[next] * width + step_x[next];
      direction = next;
      length++;
      if (!is_thin(at, width)) break;
   }
   return length;
}

static int is_curve(const u8* at, int width)
{
   if (!is_thin(at, width)) return 0;
   for (int i = 0; i < DIRECTIONS / 2; i++)
      for (int turn = -1; turn <= 1; turn++)
      {
         const int back = (i + DIRECTIONS / 2 + turn + DIRECTIONS) % DIRECTIONS;
         if (1 + follow(at, width, i) + follow(at, width, back) >= LINE_LENGTH) return 1;
      }
   return 0;
}

// The lines in the ice walls have a colour that EGA did not have: light cyan and light magenta in turns.
static int is_lavender(const u8* at, int width)
{
   const int other = *at == LIGHT_CYAN ? LIGHT_MAGENTA : *at == LIGHT_MAGENTA ? LIGHT_CYAN : -1;
   return at[-1] == other || at[1] == other || at[-width] == other || at[width] == other;
}

static int is_row(const u8* at, int step) { return at[-step] == *at && at[0] == *at && at[step] == *at; }

// A thin black outline, also when black dots touch it: three in a row, and the next row but one is different on both sides.
// In dark grey walls black is not an outline but the deepest shadow.
static int is_outline(const u8* at, int width)
{
   enum { BLACK = 0, DARK_GREY = 8 };
   int has_colour = 0;
   for (int i = 0; i < DIRECTIONS; i++)
   {
      const u8 other = at[step_y[i] * width + step_x[i]];
      has_colour |= other != BLACK && other != DARK_GREY;
   }
   if (!has_colour) return 0;
   for (int upright = 0; upright < 2; upright++)
   {
      const int along = upright ? width : 1, across = upright ? 1 : width;
      for (int shift = -along; shift <= along; shift += along)
      {
         const u8* middle = at + shift;
         if (*middle != BLACK || !is_row(middle, along)) continue;
         const int before = middle[-2 * across - along] == BLACK && middle[-2 * across] == BLACK && middle[-2 * across + along] == BLACK;
         const int after = middle[2 * across - along] == BLACK && middle[2 * across] == BLACK && middle[2 * across + along] == BLACK;
         if (!before && !after) return 1;
      }
   }
   return 0;
}

// The dots of a pattern stand alone: no pixel beside, above or below has their colour. Letters, leaves and lines hang together.
static int is_alone(const u8* at, int width) { return at[-1] != *at && at[1] != *at && at[-width] != *at && at[width] != *at; }

static int kind_of(const u8* at, int width)
{
   enum { BLACK = 0, ENOUGH = 2 };
   if (fills_square(at, width)) return *at == BLACK ? FIXED : DRAWN;
   if (*at == BLACK && (is_curve(at, width) || is_outline(at, width))) return FIXED;
   int dots = 0;
   for (int i = 0; i < DIRECTIONS; i++) dots += is_alone(at + step_y[i] * width + step_x[i], width);
   if (dots >= ENOUGH) return DOTTED;
   if (!is_alone(at, width)) return *at == BLACK ? FIXED : DRAWN;
   int repeats[DIRECTIONS / 2] = {0}, ways = 0;  // the dots of a sparse pattern are two pixels apart, and not only in one line
   for (int i = 0; i < DIRECTIONS; i++)
   {
      const u8* other = at + (i % 2 ? 1 : 2) * (step_y[i] * width + step_x[i]);
      repeats[i % (DIRECTIONS / 2)] |= *other == *at && is_alone(other, width);
   }
   for (int i = 0; i < DIRECTIONS / 2; i++) ways += repeats[i];
   return ways >= ENOUGH ? DOTTED : PEBBLE;
}

static void find_drawing(Work* work)
{
   enum { MARGIN = LINE_LENGTH - 1 };
   const int width = work->width;
   for (int y = MARGIN; y < work->height - MARGIN; y++)
      for (int x = MARGIN; x < width - MARGIN; x++)
      {
         const int at = y * width + x;
         work->lavender[at] = is_lavender(&work->picture[at], width);
         work->kind[at] = (u8)(work->lavender[at] ? FIXED : kind_of(&work->picture[at], width));
      }
}

static Light look_of(const Work* work, const Mix* mix)
{
   float light[3] = {0}, amount[ORIGINAL_COLOURS] = {0};
   for (int i = 0; i < work->used; i++)
   {
      amount[work->colour[i]] = mix->amount[i];
      for (int part = 0; part < 3; part++) light[part] += mix->amount[i] * reference[work->colour[i]][part];
   }
   for (int i = 0; i < work->halfways; i++)
   {
      const Halfway* between = work->between[i];
      const float share = 4 * amount[between->first] * amount[between->second];
      if (share <= 0) continue;
      for (int part = 0; part < 3; part++)
         light[part] += share * (between->light[part] - (reference[between->first][part] + reference[between->second][part]) / 2.0f);
   }
   return (Light){light[0], light[1], light[2]};
}

static int count_square(const Work* work, int corner, int size, Mix* mix)
{
   int all = 0;
   memset(mix, 0, sizeof *mix);
   for (int y = 0; y < size; y++)
      for (int x = 0; x < size; x++)
      {
         const int at = corner + y * work->width + x;
         if (work->kind[at] == DOTTED) mix->amount[work->position[work->picture[at]]]++, all++;
      }
   for (int i = 0; all && i < work->used; i++) mix->amount[i] /= (float)all;
   return all;
}

typedef struct { float weight, red, green, blue, square; } Spread;

static void set_own_colour(Work* work, int at)
{
   memset(&work->mix[at], 0, sizeof work->mix[at]);
   if (work->lavender[at]) work->mix[at].amount[work->position[LIGHT_CYAN]] = work->mix[at].amount[work->position[LIGHT_MAGENTA]] = 0.5f;
   else work->mix[at].amount[work->position[work->picture[at]]] = 1;
}

// Stays visible, but softer.
static void set_pebble(Work* work, int at)
{
   static const float SOFTENED = 0.4f;
   for (int i = 0; i < DIRECTIONS; i++)
      work->mix[at].amount[work->position[work->picture[at + step_y[i] * work->width + step_x[i]]]] += (1 - SOFTENED) / DIRECTIONS;
   work->mix[at].amount[work->position[work->picture[at]]] += SOFTENED;
}

// Of all 4 x 4 squares that hold a pixel the most even one lies on the pixel's own side of any edge. Two by two pixels of
// an even pattern always hold the same mixture, so dots alone do not make a square uneven.
static void mix_squares(Work* work)
{
   enum { FAR_FROM_MIDDLE = 2, HOLE = 60, NOT_ITS_OWN = 4000 };
   static Spread pairs[LARGEST * LARGEST];
   static Mix squares[LARGEST * LARGEST];
   static float uneven[LARGEST * LARGEST];
   const int width = work->width, height = work->height;
   for (int y = 5; y < height - 6; y++)
      for (int x = 5; x < width - 6; x++)
      {
         Mix mix;
         const float weight = (float)count_square(work, y * width + x, PAIR, &mix) / (PAIR * PAIR);
         const Light look = look_of(work, &mix);
         pairs[y * width + x] = (Spread){weight, look.red * weight, look.green * weight, look.blue * weight,
                                         (squared(look.red) + squared(look.green) + squared(look.blue)) * weight};
      }
   for (int y = 5; y < height - SQUARE - 4; y++)
      for (int x = 5; x < width - SQUARE - 4; x++)
      {
         const int corner = y * width + x;
         Spread all = {0};
         for (int i = 0; i < 9; i++)
         {
            const Spread* pair = &pairs[corner + i / 3 * width + i % 3];
            all.weight += pair->weight, all.red += pair->red, all.green += pair->green, all.blue += pair->blue, all.square += pair->square;
         }
         count_square(work, corner, SQUARE, &squares[corner]);
         uneven[corner] = all.weight > 0 ? all.square / all.weight - (squared(all.red) + squared(all.green) + squared(all.blue)) / squared(all.weight) : 0;
         uneven[corner] += (1 - all.weight / 9) * HOLE;
      }
   for (int y = FIRST_MARGIN; y < height - FIRST_MARGIN; y++)
      for (int x = FIRST_MARGIN; x < width - FIRST_MARGIN; x++)
      {
         const int at = y * width + x, own = work->position[work->picture[at]];
         if (work->kind[at] == PEBBLE) set_pebble(work, at);
         else set_own_colour(work, at);
         if (work->kind[at] != DOTTED)
         {
            work->look[at] = look_of(work, &work->mix[at]);
            continue;
         }
         float least = 1e9f;
         int best = at;
         for (int row = 0; row < SQUARE; row++)
            for (int column = 0; column < SQUARE; column++)
            {
               const int corner = at - row * width - column;
               float unfit = uneven[corner] + (squared(row - 1.5f) + squared(column - 1.5f)) * FAR_FROM_MIDDLE;
               if (squares[corner].amount[own] < 0.05f) unfit += NOT_ITS_OWN;
               if (unfit < least) least = unfit, best = corner;
            }
         if (squares[best].amount[own] > 0) work->mix[at] = squares[best];
         work->look[at] = look_of(work, &work->mix[at]);
      }
}

// Averages neighbours that look alike. Where the mixture really changes, the two sides stay apart.
static void smooth(Work* work, int margin)
{
   enum { NEAR_STEPS = 256, ALIKE = 22, FURTHEST = 9 * ALIKE * ALIKE };
   static const float WIDTH_OF_BELL = 1.9f, LEAST = 0.03f;
   static struct { int x, y; float weight; } neighbours[(2 * REACH + 1) * (2 * REACH + 1)];
   static int count;
   static float alike[NEAR_STEPS + 1];
   static Mix mixed[LARGEST * LARGEST];
   const int width = work->width;
   if (!count)
   {
      for (int i = 0; i < NEAR_STEPS; i++) alike[i] = expf(-(float)i / NEAR_STEPS * FURTHEST / (2 * ALIKE * ALIKE));
      for (int y = -REACH; y <= REACH; y++)
         for (int x = -REACH; x <= REACH; x++)
         {
            const float weight = expf(-(float)(x * x + y * y) / (2 * WIDTH_OF_BELL * WIDTH_OF_BELL));
            if (weight >= LEAST) neighbours[count].x = x, neighbours[count].y = y, neighbours[count++].weight = weight;
         }
   }
   int offsets[(2 * REACH + 1) * (2 * REACH + 1)];
   for (int i = 0; i < count; i++) offsets[i] = neighbours[i].y * width + neighbours[i].x;
   for (int y = margin; y < work->height - margin; y++)
      for (int x = margin; x < width - margin; x++)
      {
         const int at = y * width + x;
         float all = 0;
         mixed[at] = work->mix[at];
         if (work->kind[at] >= FIXED) continue;
         memset(&mixed[at], 0, sizeof mixed[at]);
         const Light look = work->look[at];
         Mix sum = {0};
         for (int n = 0; n < count; n++)
         {
            const int other = at + offsets[n];
            if (work->kind[other] >= FIXED) continue;
            const float apart = difference(look, work->look[other]);
            if (apart >= FURTHEST) continue;
            const float weight = neighbours[n].weight * alike[(int)(apart * ((float)NEAR_STEPS / FURTHEST))];
            const Mix* mix = &work->mix[other];
            // Always four at a time, that is one step for the processor.
            for (int i = 0; i < work->used; i += 4)
               for (int j = i; j < i + 4; j++) sum.amount[j] += weight * mix->amount[j];
            all += weight;
         }
         for (int i = 0; i < work->used; i++) mixed[at].amount[i] = sum.amount[i] / all;
      }
   for (int y = margin; y < work->height - margin; y++)
      for (int x = margin; x < width - margin; x++)
      {
         const int at = y * width + x;
         work->mix[at] = mixed[at];
         work->look[at] = look_of(work, &mixed[at]);
      }
}

// Eighths give few shades with clean borders, like drawn pixels.
static u16 colour_of(const Work* work, const Mix* mix)
{
   int order[MOST_PARTS] = {-1, -1, -1};
   float all = 0;
   for (int part = 0; part < MOST_PARTS; part++)
   {
      for (int i = 0; i < work->used; i++)
         if (i != order[0] && i != order[1] && (order[part] < 0 || mix->amount[i] > mix->amount[order[part]])) order[part] = i;
      if (order[part] >= 0) all += mix->amount[order[part]];
   }
   Mixture mixture = {1, {work->colour[order[0]]}, {WHOLE}};
   for (int part = 1; part < MOST_PARTS && order[part] >= 0; part++)
   {
      const int amount = (int)(mix->amount[order[part]] / all * WHOLE + 0.5f);
      if (!amount) break;
      mixture.colour[mixture.parts] = work->colour[order[part]];
      mixture.amount[mixture.parts++] = (u8)amount;
      mixture.amount[0] -= (u8)amount;
   }
   return mixture.parts == 1 ? mixture.colour[0] : (u16)number_of(&mixture);
}

void blend_patterns(const u8* picture, int width, int height, u16* result)
{
   static Work work;
   memset(&work, 0, sizeof work);
   work.picture = picture, work.width = width, work.height = height;
   find_used_colours(&work);
   const int is_plain = work.used == 1;
   if (!is_plain)
   {
      find_drawing(&work);
      mix_squares(&work);
      for (int round = 1; round <= ROUNDS; round++) smooth(&work, FIRST_MARGIN + round * REACH);
   }
   for (int y = BLEND_REACH; y < height - BLEND_REACH; y++)
      for (int x = BLEND_REACH; x < width - BLEND_REACH; x++)
      {
         const int at = y * width + x;
         *result++ = is_plain ? picture[at] : colour_of(&work, &work.mix[at]);
      }
}

// The chosen halfway colours belong to the reference colours. For other colours they shift the average in the same way.
static u32 mix_light(const Mixture* mixture, const u32* original)
{
   u32 mixed = 0;
   for (int part = 0; part < 3; part++)
   {
      const int shift = 16 - 8 * part;
      float amount[ORIGINAL_COLOURS] = {0}, light = 0;
      for (int i = 0; i < mixture->parts; i++)
      {
         amount[mixture->colour[i]] = (float)mixture->amount[i] / WHOLE;
         light += amount[mixture->colour[i]] * (float)(original[mixture->colour[i]] >> shift & 0xFF);
      }
      for (int i = 0; i < HALFWAYS; i++)
      {
         const Halfway* between = &halfway[i];
         const float share = 4 * amount[between->first] * amount[between->second];
         const float usual = (reference[between->first][part] + reference[between->second][part]) / 2.0f;
         const float average = (float)((original[between->first] >> shift & 0xFF) + (original[between->second] >> shift & 0xFF)) / 2;
         light += share * average * (between->light[part] / usual - 1);
      }
      mixed |= (u32)(light < 0 ? 0 : light > 255 ? 255 : light + 0.5f) << shift;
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
   for (; ready < colours; ready++) palette[ready] = mix_light(&mixtures[ready], palette);
   return palette;
}
