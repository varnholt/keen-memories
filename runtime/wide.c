// The 16:9 picture. The game only draws 320 pixels, but the whole level is in its memory. This draws the same
// level again, wider, from the game's own tiles and sprites, and puts the original picture in the middle.
#include "wide.h"
#include "program.h"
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
       OBJECT_TILE_TOP = 0x2E, OBJECT_TILE_RIGHT = 0x30, OBJECT_TILE_BOTTOM = 0x32, OBJECT_NEXT = 0x48 };
enum { FIRST_SPRITE = 0x7C, SPRITE_TABLE_ENTRY = 18, SCORE_BOX = 0xFD };

typedef struct
{
   u8 as_shown[SCREEN_HEIGHT][WIDEST];  // matches the original picture where the two overlap
   u8 finished[SCREEN_HEIGHT][WIDEST];  // the same with the score box in the corner of the wide picture
   int original_at;                     // where the original picture starts
   int box_x, box_y, box_width, box_height;
} Level;

typedef struct { int x, y, width, height, planes, plane_size, white; } Image;  // position in the level, in pixels
typedef struct { u8* pixels; int left, top; } Canvas;                           // the part of the level that is drawn

static int width = SCREEN_WIDTH;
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

static void put_tile(Canvas canvas, int segment, int masked, int level_x, int level_y)
{
   if (!segment) return;
   const u8* mask = memory + segment * 16;
   const u8* planes = masked ? mask + 32 : mask;
   for (int row = 0; row < TILE; row++)
   {
      const int y = level_y + row - canvas.top;
      if (y < 0 || y >= SCREEN_HEIGHT) continue;
      for (int column = 0; column < TILE; column++)
      {
         const int x = level_x + column - canvas.left;
         if (x < 0 || x >= width) continue;
         const int byte = row * 2 + column / 8, bit = 7 - column % 8;
         if (masked && ((mask[byte] >> bit) & 1)) continue;
         int colour = 0;
         for (int p = 0; p < 4; p++) colour |= ((planes[p * 32 + byte] >> bit) & 1) << p;
         canvas.pixels[y * WIDEST + x] = (u8)colour;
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

static void draw_tiles(Canvas canvas, int only_in_front)
{
   const int rows = get(LEVEL_HEIGHT), columns = get(LEVEL_WIDTH);
   for (int row = canvas.top / TILE; row <= (canvas.top + SCREEN_HEIGHT - 1) / TILE && row < rows; row++)
      for (int column = canvas.left < 0 ? 0 : canvas.left / TILE; column <= (canvas.left + width - 1) / TILE && column < columns; column++)
      {
         const u16 at = (u16)(get(LEVEL_ROWS + row * 2) + column * 2);
         const int info = rd16((u16)get(LEVEL_INFO), at);
         const int back = rd16((u16)get(LEVEL_BACKGROUND), at), front = rd16((u16)get(LEVEL_FOREGROUND), at);
         if (!only_in_front)
            put_tile(canvas, get(BACKGROUND_TILES + 2 * current_tile(back, BACKGROUND_NEXT, BACKGROUND_SPEED, info)), 0, column * TILE, row * TILE);
         if (!front) continue;
         const int now = current_tile(front, FOREGROUND_NEXT, FOREGROUND_SPEED, info);
         if (!only_in_front || (property(FOREGROUND_KIND, now) & IN_FRONT))
            put_tile(canvas, get(FOREGROUND_TILES + 2 * now), 1, column * TILE, row * TILE);
      }
}

static void put_image(Canvas canvas, Image image)
{
   const u8* mask = memory + image.planes;
   for (int row = 0; row < image.height; row++)
   {
      const int y = image.y + row - canvas.top;
      if (y < 0 || y >= SCREEN_HEIGHT) continue;
      for (int column = 0; column < image.width; column++)
      {
         const int x = image.x + column - canvas.left;
         if (x < 0 || x >= width) continue;
         const int byte = row * (image.width / 8) + column / 8, bit = 7 - column % 8;
         const int see_through = (mask[byte] >> bit) & 1;
         u8* pixel = &canvas.pixels[y * WIDEST + x];
         int colour = see_through ? *pixel : 0;
         for (int p = 0; p < 4 && !image.white; p++) colour |= ((mask[(p + 1) * image.plane_size + byte] >> bit) & 1) << p;
         *pixel = (u8)(image.white && !see_through ? 15 : colour);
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
         for (int y = 0; y < SCREEN_HEIGHT; y++) canvas.pixels[y * WIDEST + x] = 0;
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

void wide_remember_level(void)
{
   if (width == SCREEN_WIDTH || !get(LEVEL_BACKGROUND) || !get(LEVEL_FOREGROUND) || !get(LEVEL_INFO)) return;
   Level* level = &levels[waiting = !shown];
   const int scroll = get(CAMERA_X) / UNITS_PER_PIXEL;
   const int camera_x = (scroll & ~7) | (scroll & get(SMOOTH_SCROLL_MASK) & 7), camera_y = get(CAMERA_Y) / UNITS_PER_PIXEL;
   const Range range = visible_range();
   int left = camera_x - (width - SCREEN_WIDTH) / 2;
   if (range.right - range.left < width) left = (range.left + range.right - width) / 2;
   else if (left < range.left) left = range.left;
   else if (left > range.right - width) left = range.right - width;
   level->original_at = camera_x - left;

   const Canvas as_shown = {level->as_shown[0], left, camera_y}, finished = {level->finished[0], left, camera_y};
   draw_level(as_shown, 1);
   draw_level(finished, 0);
   blacken_outside(as_shown, range);
   blacken_outside(finished, range);
   level->box_width = 0;
   for (int sprite = get(SPRITE_LAYERS + 2 * LAYER_IN_FRONT_OF_TILES), n = 0; sprite && n < SPRITE_LIMIT; n++, sprite = get(sprite + SPRITE_NEXT))
      if (get(sprite + SPRITE_NUMBER) == SCORE_BOX)
      {
         Image box = image_of_sprite(sprite);
         level->box_x = box.x - left, level->box_y = box.y - camera_y, level->box_width = box.width, level->box_height = box.height;
         box.x -= level->original_at;
         put_image(finished, box);
      }
   wake_objects(left / TILE, (left + width - 1) / TILE);
}

void wide_picture_shown(void) { shown = waiting; }

static int matches(const Level* level, const u8* original, int x, int y, int columns, int rows, int percent)
{
   int same = 0, all = 0;
   for (int row = y < 0 ? 0 : y; row < y + rows && row < SCREEN_HEIGHT; row++)
      for (int column = x < 0 ? 0 : x; column < x + columns && column < SCREEN_WIDTH; column++, all++)
         same += original[row * SCREEN_WIDTH + column] == level->as_shown[row][level->original_at + column];
   return same * 100 >= all * percent;
}

void wide_compose(const u8* original, u8* finished)
{
   const Level* level = &levels[shown];
   // Menus, the title and the story are not the level. Then the sides stay black.
   const int in_level = matches(level, original, 0, 0, EDGE, SCREEN_HEIGHT, EDGE_MATCH_PERCENT) &&
                        matches(level, original, SCREEN_WIDTH - EDGE, 0, EDGE, SCREEN_HEIGHT, EDGE_MATCH_PERCENT);
   const int at = in_level ? level->original_at : (width - SCREEN_WIDTH) / 2;
   // A window over the score box must stay whole, so the box only moves while it is in plain view.
   const int move_box = in_level && matches(level, original, level->box_x - at, level->box_y, level->box_width, level->box_height, 100);
   for (int y = 0; y < SCREEN_HEIGHT; y++)
      for (int x = 0; x < width; x++)
      {
         const u8 wanted = !in_level ? 0 : move_box ? level->finished[y][x] : level->as_shown[y][x];
         const int inside = x - at;
         u8 colour = wanted;
         if (inside >= 0 && inside < SCREEN_WIDTH)
         {
            colour = original[y * SCREEN_WIDTH + inside];
            if (move_box && colour == level->as_shown[y][x]) colour = wanted;
         }
         *finished++ = colour;
      }
}
