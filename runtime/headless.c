// Runs the game without a window, as fast as possible, and saves chosen pictures.
// headless GAME SAVE FRAMES [key:frame:scancode_hex | shot:frame:file.ppm | adlib:file.txt | wide:width | blend:1 | motion:1 | colour:number:rrggbb]...
#include "machine.h"
#include "wide.h"
#include <stdio.h>
#include <string.h>

static u32 screen[WIDEST * SCREEN_HEIGHT];
static unsigned adlib_writes, speaker_changes;
static void on_frame(const u32* p, int width) { memcpy(screen, p, sizeof screen[0] * (size_t)width * SCREEN_HEIGHT); }
static FILE* adlib_log;
static void on_adlib(u64 t, u8 i, u8 v)
{
   adlib_writes++;
   if (adlib_log) fprintf(adlib_log, "%llu %u %u\n", (unsigned long long)t, i, v);
}
static void on_speaker(u64 t, u32 f) { (void)t, (void)f, speaker_changes++; }

int main(int argc, char** argv)
{
   if (argc < 4) return 2;
   u32 colours[16] = {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                      0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};
   machine_start(argv[1], argv[2], (MachineCallbacks){on_frame, on_adlib, on_speaker});
   for (int a = 4; a < argc; a++)
   {
      if (!strncmp(argv[a], "adlib:", 6)) adlib_log = fopen(argv[a] + 6, "w");
      if (!strncmp(argv[a], "motion:", 7)) wide_set_smooth_motion(atoi(argv[a] + 7));
      if (!strncmp(argv[a], "wide:", 5)) wide_set_width(atoi(argv[a] + 5));
      if (!strncmp(argv[a], "blend:", 6)) wide_set_new_colours(atoi(argv[a] + 6));
      unsigned number, colour;
      if (sscanf(argv[a], "colour:%u:%x", &number, &colour) == 2 && number < 16) colours[number] = colour, video_set_colours(colours);
   }
   const int frames = atoi(argv[3]);
   u64 hash = 1469598103934665603ull;
   int f = 0;
   for (int running = 1; running && f < frames; f++)
   {
      for (int a = 4; a < argc; a++)
      {
         int frame;
         unsigned code;
         if (sscanf(argv[a], "key:%d:%x", &frame, &code) == 2 && frame == f) machine_key((u8)code);
      }
      running = machine_run_frame();
      for (int i = 0; i < wide_width() * SCREEN_HEIGHT; i++) hash = (hash ^ screen[i]) * 1099511628211ull;
      for (int a = 4; a < argc; a++)
      {
         int frame;
         char name[400];
         if (sscanf(argv[a], "shot:%d:%399s", &frame, name) != 2 || frame != f) continue;
         FILE* file = fopen(name, "wb");
         if (!file) return 2;
         fprintf(file, "P6 %d %d 255\n", wide_width(), SCREEN_HEIGHT);
         for (int i = 0; i < wide_width() * SCREEN_HEIGHT; i++)
            fputc(screen[i] >> 16, file), fputc(screen[i] >> 8, file), fputc(screen[i], file);
         fclose(file);
      }
   }
   if (memory[0x449] != 0x0D)
      for (int y = 0; y < 25; y++)
      {
         char line[81];
         for (int x = 0; x < 80; x++)
         {
            const u8 c = memory[0xB8000 + (y * 80 + x) * 2];
            line[x] = (c >= 32 && c < 127) ? (char)c : ' ';
         }
         int end = 80;
         while (end && line[end - 1] == ' ') end--;
         line[end] = 0;
         if (end) puts(line);
      }
   printf("frames %d, picture hash %016llx, adlib writes %u, speaker changes %u, at %04x:%04x\n", f,
          (unsigned long long)hash, adlib_writes, speaker_changes, cpu.cs, cpu.ip);
   return 0;
}
