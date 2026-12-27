// The 16:9 picture. The game only draws 320 pixels, but the whole level is in its memory. This draws the same
// level again, wider, from the game's own tiles and sprites, and puts the original picture in the middle.
// Because it knows what is scenery and what is not, it also gives the scenery its new colours.
#include "wide.h"
#include "blend.h"
#include "program.h"
#include "worker.h"
#include <stdlib.h>
#include <string.h>

enum
{
   TILE = 16, UNITS_PER_PIXEL = 16, UNITS_PER_TILE = 256, LAYERS = 4, LAYER_IN_FRONT_OF_TILES = 3, SPRITE_LIMIT = 500, OBJECT_LIMIT = 200,
   SCREEN_TILES = 21, WAKE_MARGIN = 1, SLEEP_MARGIN = 4,
   EDGE = 8, EDGE_MATCH_PERCENT = 60
};

// Offsets in the game's data segment.
enum
{
   DATA_SEGMENT = LOAD_SEGMENT + 0x2EE7,
   BACKGROUND_TILES = 0x7F03, FOREGROUND_TILES = 0x8923, SPRITE_IMAGES = 0x7AED, SPRITE_TABLE_SEGMENT = 0xC755,
   LEVEL_BACKGROUND = 0xA7E7, LEVEL_FOREGROUND = 0xA7E9, LEVEL_INFO = 0xA7EB, LEVEL_WIDTH = 0xA7E4, LEVEL_HEIGHT = 0xA7E2, LEVEL_ROWS = 0xC925,
   TILE_PROPERTIES = 0xC8A1, CAMERA_X = 0xC753, CAMERA_Y = 0xC751, CAMERA_MIN_X = 0xC74B, CAMERA_MAX_X = 0xC749, SMOOTH_SCROLL_MASK = 0xDDA6,
   BARRIERS = 0xCC92, BARRIER_COUNT = 0xCCAA, SPRITE_LAYERS = 0xD61A, PLAYER = 0xA7D6, IN_GAME = 0xC631, DEMO_MODE = 0x3BD6,
   SLEEP_LEFT = 0xA801, SLEEP_RIGHT = 0xA7FF
};
enum { BACKGROUND_SPEED = 0x192, BACKGROUND_NEXT = 0x6A2, FOREGROUND_NEXT = 0x3942, FOREGROUND_KIND = 0x44A6, FOREGROUND_SPEED = 0x500A, IN_FRONT = 0x80 };
enum { SPRITE_X = 0, SPRITE_Y = 2, SPRITE_WIDTH = 4, SPRITE_HEIGHT = 6, SPRITE_NUMBER = 8, SPRITE_START = 10, SPRITE_PLANE_SIZE = 12, SPRITE_WHITE = 14, SPRITE_NEXT = 30 };
enum { OBJECT_ACTIVE = 2, OBJECT_REACT = 4, OBJECT_X = 10, OBJECT_Y = 12, OBJECT_SHAPE = 0x1E, OBJECT_LAYER = 0x20, OBJECT_TILE_LEFT = 0x2C,
       OBJECT_TILE_TOP = 0x2E, OBJECT_TILE_RIGHT = 0x30, OBJECT_TILE_BOTTOM = 0x32, OBJECT_SPRITE = 0x46, OBJECT_NEXT = 0x48 };
enum { FIRST_SPRITE = 0x7C, SPRITE_TABLE_ENTRY = 18, SCORE_BOX = 0xFD, DEMO_SIGN = 0x81 };

typedef struct
{
   u8 colour[SCREEN_HEIGHT][WIDEST];
   u8 covered[SCREEN_HEIGHT][WIDEST];  // something other than scenery is here
} Picture;

typedef struct
{
   Picture as_shown;                       // matches the original picture where the two overlap
   Picture finished;                       // the same with the score box in the corner of the wide picture
   u16 scenery[SCREEN_HEIGHT][WIDEST];     // with new colours
   int original_at;                     // where the original picture starts
   int box_x, box_y, box_width, box_height;
} Level;

typedef struct { int x, y, width, height, planes, plane_size, white; } Image;  // position in the level, in pixels

// The part of the level that is drawn.
typedef struct
{
   u8 *pixels, *covered;  // covered may be missing
   int left, top, width, height, stride;
} Canvas;

static int width = SCREEN_WIDTH, new_colours, smooth_motion;
static Level levels[2];
static int shown, waiting;

static int get(int offset) { return rd16(DATA_SEGMENT, (u16)offset); }
static void set(int offset, int value) { wr16(DATA_SEGMENT, (u16)offset, (u16)value); }
static int property(int table, int tile) { return rd8((u16)get(TILE_PROPERTIES), (u16)(table + tile)); }

void wide_set_width(int new_width)
{
   width = new_width;
   memset(levels, 0, sizeof levels);
}

int wide_width(void) { return width; }

void wide_set_new_colours(int on)
{
   new_colours = on;
   memset(levels, 0, sizeof levels);
}

int wide_new_colours(void) { return new_colours; }
void wide_set_smooth_motion(int on) { smooth_motion = on; }
int wide_is_used(void) { return width != SCREEN_WIDTH || new_colours || smooth_motion; }

static void put_tile(Canvas canvas, int segment, int masked, int covers, int level_x, int level_y)
{
   if (!segment) return;
   const u8* mask = memory + segment * 16;
   const u8* planes = masked ? mask + 32 : mask;
   for (int row = 0; row < TILE; row++)
   {
      const int y = level_y + row - canvas.top;
      if (y < 0 || y >= canvas.height) continue;
      for (int column = 0; column < TILE; column++)
      {
         const int x = level_x + column - canvas.left;
         if (x < 0 || x >= canvas.width) continue;
         const int byte = row * 2 + column / 8, bit = 7 - column % 8;
         if (masked && ((mask[byte] >> bit) & 1)) continue;
         int colour = 0;
         for (int p = 0; p < 4; p++) colour |= ((planes[p * 32 + byte] >> bit) & 1) << p;
         canvas.pixels[y * canvas.stride + x] = (u8)colour;
         if (canvas.covered) canvas.covered[y * canvas.stride + x] = (u8)covers;
      }
   }
}

// The game only animates tiles on the original screen. All tiles of one kind move together, and
// the hidden layer says where to find the current picture of that kind.
static int current_tile(int tile, int next_table, int speed_table, int info)
{
   if (!property(next_table, tile) || !property(speed_table, tile) || !info) return tile;
   return get(info) & 0x7FFF;
}

typedef struct { u16 back, front; } TilePair;
enum { NO_TILE = 0xFFFF };

static TilePair tiles_at(int column, int row)
{
   TilePair pair = {NO_TILE, NO_TILE};
   if (column < 0 || row < 0 || column >= get(LEVEL_WIDTH) || row >= get(LEVEL_HEIGHT)) return pair;
   const u16 at = (u16)(get(LEVEL_ROWS + row * 2) + column * 2);
   const int info = rd16((u16)get(LEVEL_INFO), at), front = rd16((u16)get(LEVEL_FOREGROUND), at);
   pair.back = (u16)current_tile(rd16((u16)get(LEVEL_BACKGROUND), at), BACKGROUND_NEXT, BACKGROUND_SPEED, info);
   if (front) pair.front = (u16)current_tile(front, FOREGROUND_NEXT, FOREGROUND_SPEED, info);
   if (!get(BACKGROUND_TILES + 2 * pair.back)) pair.back = NO_TILE;
   if (front && !get(FOREGROUND_TILES + 2 * pair.front)) pair.front = NO_TILE;
   return pair;
}

// Things to collect, doors and the like are tiles too.
// Poles are part of the scenery too: their tiles show the rock around the hole.
static int is_scenery(int front)
{
   enum { POLE = 1 };
   return (property(FOREGROUND_KIND, front) & ~IN_FRONT) <= POLE;
}

static void draw_tiles(Canvas canvas, int only_in_front)
{
   for (int row = canvas.top / TILE; row <= (canvas.top + canvas.height - 1) / TILE; row++)
      for (int column = canvas.left < 0 ? 0 : canvas.left / TILE; column <= (canvas.left + canvas.width - 1) / TILE; column++)
      {
         const TilePair pair = tiles_at(column, row);
         const int x = column * TILE, y = row * TILE;
         if (!only_in_front && pair.back != NO_TILE) put_tile(canvas, get(BACKGROUND_TILES + 2 * pair.back), 0, 0, x, y);
         if (pair.front != NO_TILE && (!only_in_front || (property(FOREGROUND_KIND, pair.front) & IN_FRONT)))
            put_tile(canvas, get(FOREGROUND_TILES + 2 * pair.front), 1, !is_scenery(pair.front), x, y);
      }
}

static void put_image(Canvas canvas, Image image)
{
   const u8* mask = memory + image.planes;
   for (int row = 0; row < image.height; row++)
   {
      const int y = image.y + row - canvas.top;
      if (y < 0 || y >= canvas.height) continue;
      for (int column = 0; column < image.width; column++)
      {
         const int x = image.x + column - canvas.left;
         if (x < 0 || x >= canvas.width) continue;
         const int byte = row * (image.width / 8) + column / 8, bit = 7 - column % 8;
         const int see_through = (mask[byte] >> bit) & 1;
         u8* pixel = &canvas.pixels[y * canvas.stride + x];
         const u8 before = *pixel;
         int colour = see_through ? *pixel : 0;
         for (int p = 0; p < 4 && !image.white; p++) colour |= ((mask[(p + 1) * image.plane_size + byte] >> bit) & 1) << p;
         *pixel = (u8)(image.white && !see_through ? 15 : colour);
         if (canvas.covered && (!see_through || *pixel != before)) canvas.covered[y * canvas.stride + x] = 1;
      }
   }
}

static Image image_of_sprite(int sprite)
{
   const Image image = {(s16)get(sprite + SPRITE_X) * 8, (s16)get(sprite + SPRITE_Y), get(sprite + SPRITE_WIDTH) * 8, get(sprite + SPRITE_HEIGHT),
                        get(SPRITE_IMAGES + 2 * get(sprite + SPRITE_NUMBER)) * 16 + get(sprite + SPRITE_START), get(sprite + SPRITE_PLANE_SIZE),
                        get(sprite + SPRITE_WHITE)};
   return image;
}

// Sleeping objects have no sprite, so this places one the way the game would.
static int image_of_sleeper(int object, Image* image)
{
   const int shape = get(object + OBJECT_SHAPE);
   if (shape < FIRST_SPRITE || !get(SPRITE_IMAGES + 2 * shape)) return 0;
   const u16 table = (u16)get(SPRITE_TABLE_SEGMENT), entry = (u16)((shape - FIRST_SPRITE) * SPRITE_TABLE_ENTRY);
   const int x = (u16)(get(object + OBJECT_X) + rd16(table, entry + 4)) / UNITS_PER_PIXEL;
   const int y = (u16)(get(object + OBJECT_Y) + rd16(table, entry + 6)) / UNITS_PER_PIXEL;
   const u16 segment = (u16)get(SPRITE_IMAGES + 2 * shape), shift = (u16)(x % 8 / 2 * 2);
   *image = (Image){x / 8 * 8, y, rd16(segment, shift + 16) * 8, rd16(table, entry + 2), segment * 16 + rd16(segment, shift), rd16(segment, shift + 8), 0};
   return 1;
}

static void draw_sleepers(Canvas canvas, int layer)
{
   int object = get(PLAYER);
   for (int n = 0; object && n < OBJECT_LIMIT; n++, object = get(object + OBJECT_NEXT))
   {
      Image image;
      if (!get(object + OBJECT_ACTIVE) && get(object + OBJECT_LAYER) == layer && image_of_sleeper(object, &image)) put_image(canvas, image);
   }
}

static void draw_level(Canvas canvas, int with_score_box)
{
   draw_tiles(canvas, 0);
   for (int layer = 0; layer < LAYERS; layer++)
   {
      if (layer == LAYER_IN_FRONT_OF_TILES) draw_tiles(canvas, 1);
      draw_sleepers(canvas, layer);
      int sprite = get(SPRITE_LAYERS + 2 * layer);
      for (int n = 0; sprite && n < SPRITE_LIMIT; n++, sprite = get(sprite + SPRITE_NEXT))
         if (with_score_box || get(sprite + SPRITE_NUMBER) != SCORE_BOX) put_image(canvas, image_of_sprite(sprite));
   }
}

typedef struct { int left, right; } Range;

// What the camera may show: up to the limits of the level and up to barriers in front of hidden rooms.
static Range visible_range(void)
{
   Range range = {get(CAMERA_MIN_X) / UNITS_PER_PIXEL, get(CAMERA_MAX_X) / UNITS_PER_PIXEL + SCREEN_WIDTH};
   const int camera_tile = get(CAMERA_X) / UNITS_PER_TILE;
   for (int i = 0; i < get(BARRIER_COUNT); i++)
   {
      const int barrier = get(BARRIERS + 2 * i);
      if (barrier < camera_tile && (barrier + 1) * TILE > range.left) range.left = (barrier + 1) * TILE;
      if (barrier > camera_tile && barrier * TILE < range.right) range.right = barrier * TILE;
   }
   return range;
}

static void blacken_outside(Canvas canvas, Range range)
{
   for (int x = 0; x < width; x++)
      if (canvas.left + x < range.left || canvas.left + x >= range.right)
         for (int y = 0; y < SCREEN_HEIGHT; y++) canvas.pixels[y * canvas.stride + x] = 0, canvas.covered[y * canvas.stride + x] = 1;
}

enum { SURROUNDINGS = 3, SURROUNDED = SURROUNDINGS * TILE, CACHED_TILES = 16384, MOST_ORDERS = 512 };
typedef enum { UNKNOWN, ORDERED, COLOURED } Progress;
typedef struct
{
   TilePair tiles[SURROUNDINGS * SURROUNDINGS];  // the tile and the ones around it
   Progress progress;
   u16 colours[TILE * TILE];
} ColouredTile;

// Colouring takes time, so a worker does it. It only sees its order, never the game's memory or the finished tiles.
typedef struct
{
   u8 picture[SURROUNDED * SURROUNDED];
   u16 colours[TILE * TILE];
   ColouredTile* tile;
} Order;
static Order orders[MOST_ORDERS];
static unsigned ordered, collected;

static void carry_out(unsigned number)
{
   Order* order = &orders[number % MOST_ORDERS];
   blend_patterns(order->picture, SURROUNDED, SURROUNDED, order->colours);
}

static void collect_finished(void)
{
   for (const unsigned done = worker_done(); collected != done; collected++)
   {
      const Order* order = &orders[collected % MOST_ORDERS];
      memcpy(order->tile->colours, order->colours, sizeof order->colours);
      order->tile->progress = COLOURED;
   }
}

static void wait_for_all(void)
{
   worker_wait();
   collect_finished();
}

// Patterns go on from tile to tile, so the new colours of a tile also depend on its neighbours.
static void order_colours(ColouredTile* tile)
{
   if (ordered - collected == MOST_ORDERS) wait_for_all();
   Order* order = &orders[ordered++ % MOST_ORDERS];
   order->tile = tile;
   memset(order->picture, 0, sizeof order->picture);
   const Canvas canvas = {order->picture, NULL, 0, 0, SURROUNDED, SURROUNDED, SURROUNDED};
   for (int i = 0; i < SURROUNDINGS * SURROUNDINGS; i++)
   {
      const int x = i % SURROUNDINGS * TILE, y = i / SURROUNDINGS * TILE;
      if (tile->tiles[i].back != NO_TILE) put_tile(canvas, get(BACKGROUND_TILES + 2 * tile->tiles[i].back), 0, 0, x, y);
      if (tile->tiles[i].front != NO_TILE) put_tile(canvas, get(FOREGROUND_TILES + 2 * tile->tiles[i].front), 1, 0, x, y);
   }
   tile->progress = ORDERED;
   worker_add(carry_out);
}

// Levels are built from few combinations, so each is coloured once and then found again.
static const ColouredTile* find_tile(TilePair tiles[SURROUNDINGS * SURROUNDINGS])
{
   static ColouredTile cache[CACHED_TILES];
   static int count;
   u32 slot = 0;
   for (int i = 0; i < SURROUNDINGS * SURROUNDINGS; i++)
   {
      if (tiles[i].front != NO_TILE && !is_scenery(tiles[i].front)) tiles[i].front = NO_TILE;
      slot = (slot * 31 + tiles[i].back) * 31 + tiles[i].front;
   }
   if (count > CACHED_TILES / 2)
   {
      wait_for_all();
      memset(cache, 0, sizeof cache);
      count = 0;
   }
   slot = (slot ^ slot >> 15) % CACHED_TILES;
   while (cache[slot].progress && memcmp(cache[slot].tiles, tiles, sizeof cache[slot].tiles)) slot = (slot + 1) % CACHED_TILES;
   ColouredTile* tile = &cache[slot];
   if (tile->progress == UNKNOWN)
   {
      memcpy(tile->tiles, tiles, sizeof tile->tiles);
      count++;
      order_colours(tile);
   }
   return tile;
}

static const ColouredTile* find_tile_at(int column, int row)
{
   TilePair tiles[SURROUNDINGS * SURROUNDINGS];
   for (int i = 0; i < SURROUNDINGS * SURROUNDINGS; i++) tiles[i] = tiles_at(column + i % SURROUNDINGS - 1, row + i / SURROUNDINGS - 1);
   return find_tile(tiles);
}

// A few tiles outside the view are done with every picture, so that they are ready when they come into it.
// The left and right come first, levels are mostly walked through sideways.
static void colour_ahead(int first_column, int last_column, int first_row, int last_row)
{
   enum { AHEAD = 3, FEW = 4, MANY = 24 };  // tiles in the view must not wait long behind these
   const unsigned limit = collected + (worker_is_beside() ? MANY : FEW);
   for (int distance = 1; distance <= AHEAD; distance++)
      for (int row = first_row - distance; row <= last_row + distance; row++)
         for (int side = 0; side < 2 && (int)(limit - ordered) > 0; side++) find_tile_at(side ? last_column + distance : first_column - distance, row);
   for (int distance = 1; distance <= AHEAD; distance++)
      for (int column = first_column - distance; column <= last_column + distance; column++)
         for (int side = 0; side < 2 && (int)(limit - ordered) > 0; side++) find_tile_at(column, side ? last_row + distance : first_row - distance);
}

static void colour_scenery(Level* level, int left, int top)
{
   enum { NEW_SCENE = 64 };  // so many unknown tiles are not scrolling, but another place
   const int first_column = left < 0 ? 0 : left / TILE, last_column = (left + width - 1) / TILE;
   const int first_row = top / TILE, last_row = (top + SCREEN_HEIGHT - 1) / TILE;
   if (!smooth_motion) worker_give_time();
   collect_finished();
   const unsigned before = ordered;
   for (int row = first_row; row <= last_row; row++)
      for (int column = first_column; column <= last_column; column++) find_tile_at(column, row);
   if (ordered - before > NEW_SCENE) wait_for_all();

   int missing = 0;
   memset(level->scenery, 0, sizeof level->scenery);
   for (int row = first_row; row <= last_row; row++)
      for (int column = first_column; column <= last_column; column++)
      {
         const ColouredTile* tile = find_tile_at(column, row);
         missing += tile->progress != COLOURED;
         for (int i = 0; i < TILE * TILE; i++)
         {
            const int x = column * TILE + i % TILE - left, y = row * TILE + i / TILE - top;
            if (x < 0 || x >= width || y < 0 || y >= SCREEN_HEIGHT) continue;
            level->scenery[y][x] = tile->progress == COLOURED ? tile->colours[i] : level->finished.colour[y][x];
         }
      }
   if (!missing || worker_is_beside()) colour_ahead(left / TILE, last_column, first_row, last_row);
}

static Canvas canvas_of(Picture* picture, int left, int top)
{
   return (Canvas){picture->colour[0], picture->covered[0], left, top, width, SCREEN_HEIGHT, WIDEST};
}

// Enemies must move before they come into the wide view. The attract mode is left alone, because its
// recorded key presses only fit when every enemy wakes up at the original moment.
static void wake_objects(int left_tile, int right_tile)
{
   if (!get(IN_GAME) || get(DEMO_MODE)) return;
   const int top = get(CAMERA_Y) / UNITS_PER_TILE - WAKE_MARGIN, bottom = top + SCREEN_HEIGHT / TILE + 2 * WAKE_MARGIN + 1;
   int object = get(PLAYER);
   for (int n = 0; object && n < OBJECT_LIMIT; n++, object = get(object + OBJECT_NEXT))
   {
      if (get(object + OBJECT_ACTIVE) || get(object + OBJECT_TILE_RIGHT) < left_tile - WAKE_MARGIN || get(object + OBJECT_TILE_LEFT) > right_tile + WAKE_MARGIN ||
          get(object + OBJECT_TILE_BOTTOM) < top || get(object + OBJECT_TILE_TOP) > bottom)
         continue;
      set(object + OBJECT_REACT, 1);
      set(object + OBJECT_ACTIVE, 1);
   }
   const int sleep_left = left_tile > SLEEP_MARGIN ? left_tile - SLEEP_MARGIN : 0;
   if (sleep_left < get(SLEEP_LEFT)) set(SLEEP_LEFT, sleep_left);
   if (right_tile + SLEEP_MARGIN > get(SLEEP_RIGHT)) set(SLEEP_RIGHT, right_tile + SLEEP_MARGIN);
}

// --- smooth motion ------------------------------------------------------------------------
// The game moves everything 35 times a second at most. To move with every picture of the screen, this keeps
// the last moments of the level and draws the positions between two of them, a moment later than the game.
enum
{
   MOMENTS = 4, PLACED_LIMIT = 400, JUMP = 48 * UNITS_PER_PIXEL, TILE_MARGIN = 5, TILE_COLUMNS = WIDEST / TILE + 2 + 2 * TILE_MARGIN,
   TILE_ROWS = SCREEN_HEIGHT / TILE + 2 + 2 * TILE_MARGIN, FINE_TILE = TILE * FINER, STILL_AFTER = CLOCK_RATE / 6, PLAIN_LIMIT = SCREEN_WIDTH * SCREEN_HEIGHT / 50
};

typedef struct
{
   int owner;           // tells which image it is in the next moment
   int layer;
   int from_x, from_y;  // the owner's place, in units
   int at_x, at_y;      // where the first visible column and row belong, in units
   int shift;           // the empty columns in front of them
   Image image;
} Placed;

// Something that belongs to the screen and not to the level. The game moves it after the camera, in rough steps.
typedef struct { int is_shown, x, y, shift; Image image; } Overlay;  // x and y are places on the screen, in pixels

typedef struct
{
   u64 time;
   int left, top;  // in units
   Range range;
   int first_column, first_row;
   TilePair tiles[TILE_ROWS][TILE_COLUMNS];
   int count;
   Placed placed[PLACED_LIMIT];
   Overlay score_box, demo_sign;
} Moment;

static Moment moments[MOMENTS];  // a ring, newest at newest_moment
static int newest_moment, moments_known, moment_waiting, level_in_plain_view;

static Moment* moment_before(int back) { return &moments[(newest_moment - back + MOMENTS) % MOMENTS]; }

static int object_of_sprite(int sprite)
{
   int object = get(PLAYER);
   for (int n = 0; object && n < OBJECT_LIMIT; n++, object = get(object + OBJECT_NEXT))
      if (get(object + OBJECT_ACTIVE) && get(object + OBJECT_SPRITE) == sprite && get(object + OBJECT_SHAPE) == get(sprite + SPRITE_NUMBER)) return object;
   return 0;
}

// Images exist in four versions, each two pixels further right, because the card could only place whole bytes.
static int shift_of_image(int shape, int start)
{
   const u16 segment = (u16)get(SPRITE_IMAGES + 2 * shape);
   for (int shift = 6; shift; shift -= 2)
      if (rd16(segment, (u16)shift) == start && rd16(segment, 0) != start) return shift;
   return 0;
}

static void place(Moment* moment, int layer, int sprite, int object, Image image)
{
   if (moment->count == PLACED_LIMIT) return;
   Placed* placed = &moment->placed[moment->count++];
   const int shape = object ? get(object + OBJECT_SHAPE) : get(sprite + SPRITE_NUMBER);
   const int shift = shift_of_image(shape, image.planes - get(SPRITE_IMAGES + 2 * shape) * 16);
   *placed = (Placed){object ? object : sprite, layer, 0, 0, (image.x + shift) * UNITS_PER_PIXEL, image.y * UNITS_PER_PIXEL, shift, image};
   if (object)
   {
      // The object knows its place more exactly than the image shows it.
      const u16 table = (u16)get(SPRITE_TABLE_SEGMENT), entry = (u16)((shape - FIRST_SPRITE) * SPRITE_TABLE_ENTRY);
      const int exact_x = (u16)(get(object + OBJECT_X) + rd16(table, entry + 4)), exact_y = (u16)(get(object + OBJECT_Y) + rd16(table, entry + 6));
      if (exact_x >= placed->at_x && exact_x < placed->at_x + 2 * UNITS_PER_PIXEL) placed->at_x = exact_x;
      if (exact_y >= placed->at_y && exact_y < placed->at_y + UNITS_PER_PIXEL) placed->at_y = exact_y;
      placed->from_x = get(object + OBJECT_X), placed->from_y = get(object + OBJECT_Y);
   }
   else
      placed->from_x = placed->at_x, placed->from_y = placed->at_y;
}

static Overlay overlay_at(int x, int y, int shift, Image image, Overlay before)
{
   enum { ROUGHNESS = 2 };
   const int is_same = before.is_shown && abs(x - before.x) <= ROUGHNESS && abs(y - before.y) <= ROUGHNESS;
   return (Overlay){1, is_same ? before.x : x, is_same ? before.y : y, shift, image};
}

static void remember_moment(int left, int top, Range range)
{
   newest_moment = (newest_moment + 1) % MOMENTS;
   Moment* moment = &moments[newest_moment];
   const Overlay score_box = moment_before(1)->score_box, demo_sign = moment_before(1)->demo_sign;
   moment_waiting = 1;
   moment->left = left, moment->top = top, moment->range = range, moment->count = 0;
   moment->first_column = (left >> 8) - TILE_MARGIN, moment->first_row = (top >> 8) - TILE_MARGIN;
   for (int row = 0; row < TILE_ROWS; row++)
      for (int column = 0; column < TILE_COLUMNS; column++) moment->tiles[row][column] = tiles_at(moment->first_column + column, moment->first_row + row);
   moment->score_box.is_shown = moment->demo_sign.is_shown = 0;
   for (int layer = 0; layer < LAYERS; layer++)
   {
      int object = get(PLAYER), sprite = get(SPRITE_LAYERS + 2 * layer);
      for (int n = 0; object && n < OBJECT_LIMIT; n++, object = get(object + OBJECT_NEXT))
      {
         Image image;
         if (!get(object + OBJECT_ACTIVE) && get(object + OBJECT_LAYER) == layer && image_of_sleeper(object, &image)) place(moment, layer, 0, object, image);
      }
      for (int n = 0; sprite && n < SPRITE_LIMIT; n++, sprite = get(sprite + SPRITE_NEXT))
      {
         const Image image = image_of_sprite(sprite);
         const int number = get(sprite + SPRITE_NUMBER), shift = shift_of_image(number, get(sprite + SPRITE_START));
         const int x = image.x - get(CAMERA_X) / UNITS_PER_PIXEL, y = image.y - get(CAMERA_Y) / UNITS_PER_PIXEL;
         // The box sits in the corner of the wide picture, the sign in the middle.
         if (number == SCORE_BOX) moment->score_box = overlay_at(x + shift, y, shift, image, score_box);
         else if (number == DEMO_SIGN) moment->demo_sign = overlay_at(x + shift + (width - SCREEN_WIDTH) / 2, y, shift, image, demo_sign);
         else place(moment, layer, sprite, object_of_sprite(sprite), image);
      }
   }
}

typedef struct { u16* pixels; int left, top, width, height; } FineCanvas;  // everything FINER times larger

static void put_fine_pixel(FineCanvas canvas, int x, int y, u16 colour)
{
   for (int row = y < 0 ? 0 : y; row < y + FINER && row < canvas.height; row++)
      for (int column = x < 0 ? 0 : x; column < x + FINER && column < canvas.width; column++) canvas.pixels[row * canvas.width + column] = colour;
}

static void put_fine_tile(FineCanvas canvas, const u16* colours, const u8* mask, int left, int top)
{
   const int x = left - canvas.left, y = top - canvas.top;
   for (int i = 0; i < TILE * TILE; i++)
      if (!mask || !((mask[i / 8] >> (7 - i % 8)) & 1)) put_fine_pixel(canvas, x + i % TILE * FINER, y + i / TILE * FINER, colours[i]);
}

static void tile_colours(const u8* planes, u16 colours[TILE * TILE])
{
   for (int i = 0; i < TILE * TILE; i++)
   {
      colours[i] = 0;
      for (int p = 0; p < 4; p++) colours[i] |= (u16)(((planes[p * 32 + i / 8] >> (7 - i % 8)) & 1) << p);
   }
}

static void draw_fine_tiles(FineCanvas canvas, const Moment* moment, int only_in_front)
{
   for (int row = 1; row < TILE_ROWS - 1; row++)
      for (int column = 1; column < TILE_COLUMNS - 1; column++)
      {
         const int x = (moment->first_column + column) * FINE_TILE, y = (moment->first_row + row) * FINE_TILE;
         if (x <= canvas.left - FINE_TILE || y <= canvas.top - FINE_TILE || x >= canvas.left + canvas.width || y >= canvas.top + canvas.height) continue;
         const TilePair pair = moment->tiles[row][column];
         const int has_front = pair.front != NO_TILE;
         if (only_in_front && (!has_front || !(property(FOREGROUND_KIND, pair.front) & IN_FRONT))) continue;
         u16 colours[TILE * TILE];
         const u16* scenery = NULL;
         if (new_colours)
         {
            TilePair around[SURROUNDINGS * SURROUNDINGS];
            for (int i = 0; i < SURROUNDINGS * SURROUNDINGS; i++) around[i] = moment->tiles[row + i / SURROUNDINGS - 1][column + i % SURROUNDINGS - 1];
            const ColouredTile* tile = find_tile(around);
            if (tile->progress == COLOURED) scenery = tile->colours;
         }
         if (!only_in_front)
         {
            if (!scenery && pair.back != NO_TILE) tile_colours(memory + get(BACKGROUND_TILES + 2 * pair.back) * 16, colours);
            if (scenery || pair.back != NO_TILE) put_fine_tile(canvas, scenery ? scenery : colours, NULL, x, y);
         }
         if (!has_front || (scenery && !only_in_front && is_scenery(pair.front))) continue;
         const u8* mask = memory + get(FOREGROUND_TILES + 2 * pair.front) * 16;
         if (!scenery || !is_scenery(pair.front)) scenery = NULL, tile_colours(mask + 32, colours);
         put_fine_tile(canvas, scenery ? scenery : colours, mask, x, y);
      }
}

static void put_fine_image(FineCanvas canvas, Image image, int left, int top)
{
   const u8* mask = memory + image.planes;
   for (int row = 0; row < image.height; row++)
      for (int column = 0; column < image.width; column++)
      {
         const int x = left + column * FINER - canvas.left, y = top + row * FINER - canvas.top;
         const int byte = row * (image.width / 8) + column / 8, bit = 7 - column % 8;
         if (((mask[byte] >> bit) & 1) || x <= -FINER || y <= -FINER || x >= canvas.width || y >= canvas.height) continue;
         int colour = image.white ? 15 : 0;
         for (int p = 0; p < 4 && !image.white; p++) colour |= ((mask[(p + 1) * image.plane_size + byte] >> bit) & 1) << p;
         put_fine_pixel(canvas, x, y, (u16)colour);
      }
}

static int between(int from, int to, int part, int whole)
{
   const int way = to - from;
   return way > JUMP || way < -JUMP ? from : from + (int)((long long)way * part / whole);
}

static int fine(int units) { return units * FINER >> 4; }

static const Placed* find_placed(const Moment* moment, const Placed* wanted)
{
   for (int i = 0; i < moment->count; i++)
      if (moment->placed[i].owner == wanted->owner && moment->placed[i].layer == wanted->layer) return &moment->placed[i];
   return NULL;
}

int wide_compose_between(u64 time, u16* finished)
{
   // How late to draw, so that the next moment is always known already.
   static u64 delay;
   if (!smooth_motion || !level_in_plain_view || moments_known < 3) return 0;
   const int skip = moment_waiting;
   const Moment *newest = moment_before(skip), *previous = moment_before(skip + 1);
   if (time > newest->time + STILL_AFTER) return 0;
   const u64 step = newest->time - previous->time;
   delay = step > delay ? step : delay - (delay - step) / 32;
   if (delay > STILL_AFTER) delay = STILL_AFTER;
   time -= delay;
   const Moment *from = newest, *to = newest;
   for (int back = skip + 1; back < moments_known && from->time > time; back++) to = from, from = moment_before(back);
   int whole = (int)(to->time - from->time), part = time > from->time ? (int)(time - from->time) : 0;
   if (part > whole) part = whole;
   if (!whole) whole = 1;
   const int cut = to->left - from->left > JUMP || from->left - to->left > JUMP || to->top - from->top > JUMP || from->top - to->top > JUMP;
   if (cut) part = 0;

   const int left = between(from->left, to->left, part, whole), top = between(from->top, to->top, part, whole);
   const FineCanvas canvas = {finished, fine(left), fine(top), width * FINER, SCREEN_HEIGHT * FINER};
   memset(finished, 0, sizeof *finished * (size_t)(canvas.width * canvas.height));
   if (new_colours) worker_give_time();
   collect_finished();
   draw_fine_tiles(canvas, from, 0);
   for (int i = 0, layer = 0; layer < LAYERS; layer++)
   {
      if (layer == LAYER_IN_FRONT_OF_TILES) draw_fine_tiles(canvas, from, 1);
      for (; i < from->count && from->placed[i].layer == layer; i++)
      {
         const Placed *placed = &from->placed[i], *next = find_placed(to, placed);
         int x = placed->at_x, y = placed->at_y;
         if (next && abs(next->from_x - placed->from_x) <= JUMP && abs(next->from_y - placed->from_y) <= JUMP)
         {
            x += between(placed->from_x, next->from_x, part, whole) - placed->from_x;
            y += between(placed->from_y, next->from_y, part, whole) - placed->from_y;
         }
         put_fine_image(canvas, placed->image, fine(x) - placed->shift * FINER, fine(y));
      }
   }
   if (width != SCREEN_WIDTH)
      for (int x = 0; x < canvas.width; x++)
         if (canvas.left + x < from->range.left * FINER || canvas.left + x >= from->range.right * FINER)
            for (int y = 0; y < canvas.height; y++) finished[y * canvas.width + x] = 0;
   const Overlay overlays[] = {from->demo_sign, from->score_box};
   for (int i = 0; i < 2; i++)
      if (overlays[i].is_shown)
         put_fine_image(canvas, overlays[i].image, canvas.left + (overlays[i].x - overlays[i].shift) * FINER, canvas.top + overlays[i].y * FINER);
   return 1;
}

void wide_remember_level(void)
{
   if (!wide_is_used() || !get(LEVEL_BACKGROUND) || !get(LEVEL_FOREGROUND) || !get(LEVEL_INFO)) return;
   Level* level = &levels[waiting = !shown];
   const int scroll = get(CAMERA_X) / UNITS_PER_PIXEL;
   const int camera_x = (scroll & ~7) | (scroll & get(SMOOTH_SCROLL_MASK) & 7), camera_y = get(CAMERA_Y) / UNITS_PER_PIXEL;
   const Range range = visible_range();
   int left = camera_x - (width - SCREEN_WIDTH) / 2;
   if (width == SCREEN_WIDTH) left = camera_x;
   else if (range.right - range.left < width) left = (range.left + range.right - width) / 2;
   else if (left < range.left) left = range.left;
   else if (left > range.right - width) left = range.right - width;
   level->original_at = camera_x - left;

   const Canvas as_shown = canvas_of(&level->as_shown, left, camera_y), finished = canvas_of(&level->finished, left, camera_y);
   draw_level(as_shown, 1);
   draw_level(finished, 0);
   if (width != SCREEN_WIDTH)
   {
      blacken_outside(as_shown, range);
      blacken_outside(finished, range);
   }
   if (new_colours) colour_scenery(level, left, camera_y);
   level->box_width = 0;
   for (int sprite = get(SPRITE_LAYERS + 2 * LAYER_IN_FRONT_OF_TILES), n = 0; sprite && n < SPRITE_LIMIT; n++, sprite = get(sprite + SPRITE_NEXT))
      if (get(sprite + SPRITE_NUMBER) == SCORE_BOX)
      {
         Image box = image_of_sprite(sprite);
         level->box_x = box.x - left, level->box_y = box.y - camera_y, level->box_width = box.width, level->box_height = box.height;
         box.x -= level->original_at;
         put_image(finished, box);
      }
   if (width != SCREEN_WIDTH) wake_objects(left / TILE, (left + width - 1) / TILE);
   if (smooth_motion)
   {
      // Where the wide picture is free to follow the camera, take the camera's exact place. The card shows a rougher one.
      const int margin = (width - SCREEN_WIDTH) / 2, is_free = left == camera_x - margin;
      const int exact_left = is_free ? get(CAMERA_X) - margin * UNITS_PER_PIXEL : left * UNITS_PER_PIXEL;
      remember_moment(exact_left, get(CAMERA_Y), range);
   }
}

void wide_picture_shown(u64 time)
{
   shown = waiting;
   if (!moment_waiting) return;
   moment_waiting = 0;
   moment_before(0)->time = time;
   const u64 before = moment_before(1)->time;
   if (time <= before || time > before + STILL_AFTER) moments_known = 0;  // the game stood still, or another moment was loaded
   if (moments_known < MOMENTS) moments_known++;
}

static int matches(const Level* level, const u8* original, int x, int y, int columns, int rows, int percent)
{
   int same = 0, all = 0;
   for (int row = y < 0 ? 0 : y; row < y + rows && row < SCREEN_HEIGHT; row++)
      for (int column = x < 0 ? 0 : x; column < x + columns && column < SCREEN_WIDTH; column++, all++)
         same += original[row * SCREEN_WIDTH + column] == level->as_shown.colour[row][level->original_at + column];
   return same * 100 >= all * percent;
}

// Whether the original picture shows the level here, and not a window or text above it.
static int shows_level(const Level* level, const u8* original, int x, int y)
{
   for (int row = y ? y - 1 : 0; row <= y + 1 && row < SCREEN_HEIGHT; row++)
      for (int column = x ? x - 1 : 0; column <= x + 1 && column < SCREEN_WIDTH; column++)
         if (original[row * SCREEN_WIDTH + column] != level->as_shown.colour[row][level->original_at + column]) return 0;
   return 1;
}

void wide_compose(const u8* original, u16* finished)
{
   const Level* level = &levels[shown];
   // Menus, the title and the story are not the level. Then the sides stay black.
   const int in_level = matches(level, original, 0, 0, EDGE, SCREEN_HEIGHT, EDGE_MATCH_PERCENT) &&
                        matches(level, original, SCREEN_WIDTH - EDGE, 0, EDGE, SCREEN_HEIGHT, EDGE_MATCH_PERCENT);
   const int at = in_level ? level->original_at : (width - SCREEN_WIDTH) / 2;
   // A window over the score box must stay whole, so the box only moves while it is in plain view.
   const int move_box = in_level && matches(level, original, level->box_x - at, level->box_y, level->box_width, level->box_height, 100);
   const Picture* wanted = move_box ? &level->finished : &level->as_shown;
   int different = 0;
   for (int y = 0; y < SCREEN_HEIGHT; y++)
      for (int x = 0; x < width; x++, finished++)
      {
         const int inside = x - at;
         const int is_original = inside >= 0 && inside < SCREEN_WIDTH;
         const u8 colour = is_original ? original[y * SCREEN_WIDTH + inside] : 0;
         *finished = colour;
         if (is_original && in_level) different += colour != level->as_shown.colour[y][x];
         if (!in_level || (is_original && colour != level->as_shown.colour[y][x])) continue;
         *finished = wanted->colour[y][x];
         if (new_colours && !wanted->covered[y][x] && (!is_original || shows_level(level, original, inside, y))) *finished = level->scenery[y][x];
      }
   level_in_plain_view = move_box && different < PLAIN_LIMIT;
}
