// The playable program: window, sound, controls, and a menu bar with cheats and comforts.
extern "C"
{
#include "machine.h"
#include "wide.h"
}
#include "band.h"
#include "cheats.h"
#include "colours.h"
#include "game_files.h"
#include "opl3.h"
#include "setup.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "touch.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace
{
constexpr int SOUND_RATE = 49716;
constexpr int SOUND_BLOCK = 512;
constexpr u8 KEY_ON = 32;
#ifdef __EMSCRIPTEN__
constexpr bool IN_BROWSER = true;
#else
constexpr bool IN_BROWSER = false;
#endif
// A Mac app may not write into itself, so it keeps everything in the player's Library folder.
#ifdef SDL_PLATFORM_MACOS
constexpr bool ON_MAC = true;
#else
constexpr bool ON_MAC = false;
#endif
#ifdef SDL_PLATFORM_WINDOWS
constexpr bool ON_WINDOWS = true;
#else
constexpr bool ON_WINDOWS = false;
#endif
constexpr int FIRST_WINDOW_WIDTH = 960, FIRST_WINDOW_HEIGHT = 740;  // until the game starts, see fit_window
constexpr int REWIND_EVERY = 35;   // frames between two rewind points
constexpr int REWIND_COUNT = 60;  // half a minute

struct Settings
{
   int volume = 80;
   bool real_instruments = true;
   bool fullscreen = false;
   bool wide = true;
   int colour_set = 0;
   bool blend_dots = false;
   bool square_pixels = ON_WINDOWS;
   bool smooth = false;
   bool smooth_motion = true;
   bool skip_start_screen = true;
   bool touch_buttons = false;
   int fast_speed = 4;
};

SDL_Window* window;
SDL_Renderer* renderer;
SDL_Texture *texture, *fine_texture;
SDL_AudioStream* sound;
SDL_Gamepad* gamepad;
opl3_chip adlib;
u8 adlib_registers[256];
u64 samples_made;
u32 speaker_frequency;
double speaker_phase;
u32 picture[WIDEST * SCREEN_HEIGHT];
u32 fine_picture[WIDEST * SCREEN_HEIGHT * FINER * FINER];  // see wide_compose_between
u64 shown_time;  // the moment of the game that the screen should show
int picture_width = SCREEN_WIDTH;
Settings settings;
// Browsers only keep what is in the save folder, so the original game goes there.
char game_folder[1000], original_folder[1000], save_folder[1000];
bool started_game, show_instruments, paused, fast, running = true, jumped_in_time;
u8* rewind_points[REWIND_COUNT];  // a ring, newest at rewind_newest
int rewind_newest, rewind_filled;
char message[200];
u64 message_until, mouse_moved;

// A path in the save folder, valid until the next call.
const char* in_save_folder(const char* name)
{
   static char path[1200];
   SDL_snprintf(path, sizeof path, "%s/%s", save_folder, name);
   return path;
}

void say(const char* text)
{
   SDL_strlcpy(message, text, sizeof message);
   message_until = SDL_GetTicks() + 2500;
}

// Set 1 scan codes; 0x100 marks keys that send an E0 prefix.
const struct { SDL_Scancode key; u16 code; } key_codes[] = {
   {SDL_SCANCODE_ESCAPE, 0x01}, {SDL_SCANCODE_1, 0x02}, {SDL_SCANCODE_2, 0x03}, {SDL_SCANCODE_3, 0x04}, {SDL_SCANCODE_4, 0x05},
   {SDL_SCANCODE_5, 0x06}, {SDL_SCANCODE_6, 0x07}, {SDL_SCANCODE_7, 0x08}, {SDL_SCANCODE_8, 0x09}, {SDL_SCANCODE_9, 0x0A},
   {SDL_SCANCODE_0, 0x0B}, {SDL_SCANCODE_MINUS, 0x0C}, {SDL_SCANCODE_EQUALS, 0x0D}, {SDL_SCANCODE_BACKSPACE, 0x0E},
   {SDL_SCANCODE_TAB, 0x0F}, {SDL_SCANCODE_Q, 0x10}, {SDL_SCANCODE_W, 0x11}, {SDL_SCANCODE_E, 0x12}, {SDL_SCANCODE_R, 0x13},
   {SDL_SCANCODE_T, 0x14}, {SDL_SCANCODE_Y, 0x15}, {SDL_SCANCODE_U, 0x16}, {SDL_SCANCODE_I, 0x17}, {SDL_SCANCODE_O, 0x18},
   {SDL_SCANCODE_P, 0x19}, {SDL_SCANCODE_LEFTBRACKET, 0x1A}, {SDL_SCANCODE_RIGHTBRACKET, 0x1B}, {SDL_SCANCODE_RETURN, 0x1C},
   {SDL_SCANCODE_LCTRL, 0x1D}, {SDL_SCANCODE_A, 0x1E}, {SDL_SCANCODE_S, 0x1F}, {SDL_SCANCODE_D, 0x20}, {SDL_SCANCODE_F, 0x21},
   {SDL_SCANCODE_G, 0x22}, {SDL_SCANCODE_H, 0x23}, {SDL_SCANCODE_J, 0x24}, {SDL_SCANCODE_K, 0x25}, {SDL_SCANCODE_L, 0x26},
   {SDL_SCANCODE_SEMICOLON, 0x27}, {SDL_SCANCODE_APOSTROPHE, 0x28}, {SDL_SCANCODE_GRAVE, 0x29}, {SDL_SCANCODE_LSHIFT, 0x2A},
   {SDL_SCANCODE_BACKSLASH, 0x2B}, {SDL_SCANCODE_Z, 0x2C}, {SDL_SCANCODE_X, 0x2D}, {SDL_SCANCODE_C, 0x2E}, {SDL_SCANCODE_V, 0x2F},
   {SDL_SCANCODE_B, 0x30}, {SDL_SCANCODE_N, 0x31}, {SDL_SCANCODE_M, 0x32}, {SDL_SCANCODE_COMMA, 0x33}, {SDL_SCANCODE_PERIOD, 0x34},
   {SDL_SCANCODE_SLASH, 0x35}, {SDL_SCANCODE_RSHIFT, 0x36}, {SDL_SCANCODE_LALT, 0x38}, {SDL_SCANCODE_SPACE, 0x39},
   {SDL_SCANCODE_F1, 0x3B}, {SDL_SCANCODE_F2, 0x3C}, {SDL_SCANCODE_F3, 0x3D}, {SDL_SCANCODE_F4, 0x3E}, {SDL_SCANCODE_F5, 0x3F},
   {SDL_SCANCODE_F6, 0x40}, {SDL_SCANCODE_F7, 0x41}, {SDL_SCANCODE_F8, 0x42}, {SDL_SCANCODE_F9, 0x43}, {SDL_SCANCODE_F10, 0x44},
   {SDL_SCANCODE_UP, 0x148}, {SDL_SCANCODE_LEFT, 0x14B}, {SDL_SCANCODE_RIGHT, 0x14D}, {SDL_SCANCODE_DOWN, 0x150},
   {SDL_SCANCODE_HOME, 0x147}, {SDL_SCANCODE_END, 0x14F}, {SDL_SCANCODE_PAGEUP, 0x149}, {SDL_SCANCODE_PAGEDOWN, 0x151},
   {SDL_SCANCODE_INSERT, 0x152}, {SDL_SCANCODE_DELETE, 0x153}, {SDL_SCANCODE_RCTRL, 0x11D}, {SDL_SCANCODE_RALT, 0x138},
};

void send_key(SDL_Scancode key, bool down)
{
   for (size_t i = 0; i < SDL_arraysize(key_codes); i++)
      if (key_codes[i].key == key)
      {
         if (key_codes[i].code & 0x100) machine_key(0xE0);
         machine_key((u8)((key_codes[i].code & 0x7F) | (down ? 0 : 0x80)));
      }
}

// Sound is produced up to the exact moment of every change, then the change is applied.
bool band_playing() { return settings.real_instruments && band_loaded(); }

// Leaves quiet sound alone and rounds off peaks instead of cutting them.
s16 to_sample(float value)
{
   const float size = SDL_fabsf(value);
   if (size > 0.7f) value = SDL_copysignf(0.7f + 0.3f * (1 - SDL_expf((0.7f - size) / 0.3f)), value);
   return static_cast<s16>(value * 32767);
}

void make_sound(u64 time)
{
   const u64 wanted = time * SOUND_RATE / CLOCK_RATE;
   while (samples_made < wanted)
   {
      const int count = static_cast<int>(SDL_min(wanted - samples_made, static_cast<u64>(SOUND_BLOCK)));
      float mix[SOUND_BLOCK * 2] = {};
      s16 block[SOUND_BLOCK * 2];
      if (band_playing()) band_render(mix, count);
      for (int i = 0; i < count; i++)
      {
         s16 chip[2];
         OPL3_Generate(&adlib, chip);
         float beep = 0;
         if (speaker_frequency)
         {
            speaker_phase += static_cast<double>(speaker_frequency) / SOUND_RATE;
            speaker_phase -= static_cast<int>(speaker_phase);
            beep = speaker_phase < 0.5 ? 0.08f : -0.08f;
         }
         for (int side = 0; side < 2; side++) block[2 * i + side] = to_sample(mix[2 * i + side] + static_cast<float>(chip[side]) / 32768 + beep);
      }
      samples_made += static_cast<u64>(count);
      if (sound && !fast) SDL_PutAudioStreamData(sound, block, count * 2 * static_cast<int>(sizeof block[0]));
   }
}

void write_adlib(u8 index, u8 value)
{
   adlib_registers[index] = value;
   if (band_playing() && band_write(adlib_registers, index, value)) value &= static_cast<u8>(~KEY_ON);
   OPL3_WriteReg(&adlib, index, value);
}

// Starts the sound again from the registers, after a jump in time or a change of instruments.
void restart_sound()
{
   OPL3_Reset(&adlib, SOUND_RATE);
   band_silence();
   u8 registers[256];
   memcpy(registers, adlib_registers, sizeof registers);
   for (int i = 0; i < 256; i++)
      if ((i & 0xF0) != 0xB0) write_adlib(static_cast<u8>(i), registers[i]);
   for (int i = 0xB0; i < 0xC0; i++) write_adlib(static_cast<u8>(i), registers[i]);
}

void on_adlib(u64 time, u8 index, u8 value)
{
   make_sound(time);
   write_adlib(index, value);
}

void on_speaker(u64 time, u32 frequency)
{
   make_sound(time);
   speaker_frequency = frequency;
}

void on_frame(const u32* pixels, int width)
{
   picture_width = width;
   memcpy(picture, pixels, sizeof picture[0] * static_cast<size_t>(width) * SCREEN_HEIGHT);
}

void on_fail(const char* text)
{
   char full[600];
   SDL_snprintf(full, sizeof full, "The game reached something this version cannot do yet.\n\n%s", text);
   SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Keen Memories", full, window);
}

// --- settings and snapshots ---------------------------------------------------------------

template <typename Visit>
void each_setting(Visit visit)
{
   visit("volume", settings.volume);
   visit("real_instruments", settings.real_instruments);
   visit("fullscreen", settings.fullscreen);
   visit("wide", settings.wide);
   visit("colour_set", settings.colour_set);
   visit("blend_dots", settings.blend_dots);
   visit("square_pixels", settings.square_pixels);
   visit("smooth", settings.smooth);
   visit("smooth_motion", settings.smooth_motion);
   visit("skip_start_screen", settings.skip_start_screen);
   visit("fast_speed", settings.fast_speed);
   visit("touch_buttons", settings.touch_buttons);
}

void load_settings()
{
   char* text = static_cast<char*>(SDL_LoadFile(in_save_folder("player.ini"), nullptr));
   if (!text) return;
   each_setting([&](const char* name, auto& value) {
      char key[60];
      SDL_snprintf(key, sizeof key, "%s=", name);
      if (const char* at = SDL_strstr(text, key)) value = SDL_atoi(at + SDL_strlen(key));
   });
   SDL_free(text);
   settings.volume = SDL_clamp(settings.volume, 0, 100);
   settings.fast_speed = SDL_clamp(settings.fast_speed, 2, 10);
}

void save_settings()
{
   char text[600] = "";
   each_setting([&](const char* name, auto& value) {
      char line[80];
      SDL_snprintf(line, sizeof line, "%s=%d\n", name, static_cast<int>(value));
      SDL_strlcat(text, line, sizeof text);
   });
   SDL_SaveFile(in_save_folder("player.ini"), text, SDL_strlen(text));
}

// A snapshot is the whole machine followed by the sound chip's registers.
size_t snapshot_size() { return machine_state_size() + sizeof adlib_registers; }

void take_snapshot(u8* state)
{
   machine_save_state(state);
   memcpy(state + machine_state_size(), adlib_registers, sizeof adlib_registers);
}

bool restore_snapshot(const u8* state)
{
   if (!machine_load_state(state)) return false;
   memcpy(adlib_registers, state + machine_state_size(), sizeof adlib_registers);
   restart_sound();
   speaker_frequency = 0;
   samples_made = clock_now * SOUND_RATE / CLOCK_RATE;
   jumped_in_time = true;
   if (sound) SDL_ClearAudioStream(sound);
   return true;
}

void quick_save()
{
   u8* state = static_cast<u8*>(SDL_malloc(snapshot_size()));
   take_snapshot(state);
   say(SDL_SaveFile(in_save_folder("quick.state"), state, snapshot_size()) ? "Quick save done" : "Quick save failed");
   SDL_free(state);
}

void quick_load()
{
   size_t size = 0;
   u8* state = static_cast<u8*>(SDL_LoadFile(in_save_folder("quick.state"), &size));
   if (!state)
      say("There is no quick save yet");
   else
      say(size == snapshot_size() && restore_snapshot(state) ? "Quick save loaded" : "This quick save does not fit right now");
   SDL_free(state);
}

void add_rewind_point()
{
   rewind_newest = (rewind_newest + 1) % REWIND_COUNT;
   if (!rewind_points[rewind_newest]) rewind_points[rewind_newest] = static_cast<u8*>(SDL_malloc(snapshot_size()));
   take_snapshot(rewind_points[rewind_newest]);
   rewind_filled = SDL_min(rewind_filled + 1, REWIND_COUNT);
}

void rewind_seconds(int seconds)
{
   const int back = SDL_min(seconds * 70 / REWIND_EVERY, rewind_filled) - 1;
   if (back < 0)
   {
      say("Nothing to rewind to");
      return;
   }
   rewind_newest = (rewind_newest - back + REWIND_COUNT) % REWIND_COUNT;
   rewind_filled -= back + 1;
   say(restore_snapshot(rewind_points[rewind_newest]) ? "Rewound" : "Cannot rewind right now");
   rewind_newest = (rewind_newest - 1 + REWIND_COUNT) % REWIND_COUNT;
}

void save_screenshot()
{
   SDL_Surface* surface = SDL_CreateSurfaceFrom(picture_width, SCREEN_HEIGHT, SDL_PIXELFORMAT_XRGB8888, picture, picture_width * 4);
   SDL_Time now = 0;
   SDL_GetCurrentTime(&now);
   char name[80], text[120];
   SDL_snprintf(name, sizeof name, "screenshot-%d.bmp", static_cast<int>(now / 1000000000));
   SDL_snprintf(text, sizeof text, "Saved %s in the save folder", name);
   say(SDL_SaveBMP(surface, in_save_folder(name)) ? text : "The screenshot could not be saved");
   SDL_DestroySurface(surface);
}

void set_fullscreen(bool on)
{
   settings.fullscreen = on;
   SDL_SetWindowFullscreen(window, on);
}

void set_real_instruments(bool on)
{
   char path[1100];
   SDL_snprintf(path, sizeof path, "%s/instruments.sf2", game_folder);
   settings.real_instruments = on && band_load(path, SOUND_RATE);
   if (on && !settings.real_instruments) say("instruments.sf2 is missing from the game folder");
   restart_sound();
}

// The player's own choice of instruments, one line for each AdLib sound.
void load_instruments()
{
   char* text = static_cast<char*>(SDL_LoadFile(in_save_folder("instruments.ini"), nullptr));
   if (!text) return;
   for (int i = 0; i < band_instrument_count; i++)
   {
      const char* at = SDL_strstr(text, band_instruments[i].sound);
      int program = 0, volume = 0;
      if (!at || SDL_sscanf(at + SDL_strlen(band_instruments[i].sound), "=%d,%d", &program, &volume) != 2) continue;
      const bool known = (program >= 0 && program < 128) || program == HAND_DRUMS || (program >= DRUMS && program < DRUMS + 128);
      if (known) band_instruments[i].program = program;
      band_instruments[i].volume = SDL_clamp(volume, 0, 200);
   }
   SDL_free(text);
}

void save_instruments()
{
   char text[4000] = "";
   for (int i = 0; i < band_instrument_count; i++)
   {
      char line[80];
      SDL_snprintf(line, sizeof line, "%s=%d,%d\n", band_instruments[i].sound, band_instruments[i].program, band_instruments[i].volume);
      SDL_strlcat(text, line, sizeof text);
   }
   SDL_SaveFile(in_save_folder("instruments.ini"), text, SDL_strlen(text));
}

// The same look on every system.
void set_interface_style()
{
   char font[1100];
   SDL_snprintf(font, sizeof font, "%s/font.ttf", game_folder);
   if (SDL_GetPathInfo(font, nullptr)) ImGui::GetIO().Fonts->AddFontFromFileTTF(font, 18.0f);

   ImGuiStyle& style = ImGui::GetStyle();
   style.FramePadding = ImVec2(10, 6);
   style.ItemSpacing = ImVec2(10, 8);
   style.WindowPadding = ImVec2(14, 12);
   style.WindowRounding = style.PopupRounding = 8;
   style.FrameRounding = style.GrabRounding = 6;
   style.WindowBorderSize = 0;
   style.PopupBorderSize = 1;
   const ImVec4 accent(0.16f, 0.45f, 0.86f, 1), accent_light(0.24f, 0.54f, 0.95f, 1);
   ImVec4* colors = style.Colors;
   colors[ImGuiCol_Text] = ImVec4(0.93f, 0.94f, 0.96f, 1);
   colors[ImGuiCol_TextDisabled] = ImVec4(0.60f, 0.63f, 0.69f, 1);
   colors[ImGuiCol_WindowBg] = colors[ImGuiCol_MenuBarBg] = ImVec4(0.09f, 0.10f, 0.12f, 1);
   colors[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.13f, 0.16f, 0.98f);
   colors[ImGuiCol_Border] = colors[ImGuiCol_Separator] = ImVec4(0.24f, 0.26f, 0.31f, 1);
   colors[ImGuiCol_FrameBg] = colors[ImGuiCol_Button] = ImVec4(0.18f, 0.20f, 0.24f, 1);
   colors[ImGuiCol_FrameBgHovered] = colors[ImGuiCol_ButtonHovered] = ImVec4(0.24f, 0.26f, 0.32f, 1);
   colors[ImGuiCol_FrameBgActive] = colors[ImGuiCol_ButtonActive] = ImVec4(0.28f, 0.31f, 0.37f, 1);
   colors[ImGuiCol_Header] = colors[ImGuiCol_HeaderHovered] = colors[ImGuiCol_HeaderActive] = accent;
   colors[ImGuiCol_SliderGrab] = colors[ImGuiCol_CheckMark] = colors[ImGuiCol_SliderGrabActive] = accent_light;
   colors[ImGuiCol_NavCursor] = ImVec4(1, 1, 1, 0.9f);
}

void set_volume()
{
   if (sound) SDL_SetAudioStreamGain(sound, static_cast<float>(settings.volume) / 100.0f);
}

// --- picture ------------------------------------------------------------------------------

void draw_text_screen(void)
{
   SDL_SetRenderLogicalPresentation(renderer, 640, 400, SDL_LOGICAL_PRESENTATION_LETTERBOX);
   SDL_SetRenderScale(renderer, 1, 2);
   for (int y = 0; y < 25; y++)
      for (int x = 0; x < 80; x++)
      {
         const u8* cell = memory + 0xB8000 + (y * 80 + x) * 2;
         const char text[2] = {(char)(cell[0] >= 32 && cell[0] < 127 ? cell[0] : ' '), 0};
         const u8 paper = (cell[1] >> 4) & 7, ink = cell[1] & 15, bright = ink & 8 ? 85 : 0;
         const SDL_FRect box = {(float)x * 8, (float)y * 8, 8, 8};
         SDL_SetRenderDrawColor(renderer, paper & 4 ? 170 : 0, paper & 2 ? 170 : 0, paper & 1 ? 170 : 0, 255);
         SDL_RenderFillRect(renderer, &box);
         SDL_SetRenderDrawColor(renderer, (ink & 4 ? 170 : 0) + bright, (ink & 2 ? 170 : 0) + bright, (ink & 1 ? 170 : 0) + bright, 255);
         SDL_RenderDebugText(renderer, box.x, box.y, text);
      }
   SDL_SetRenderScale(renderer, 1, 1);
}

// The original pixels were taller than wide: 320 x 200 filled a 4:3 screen.
float pixel_shape() { return settings.square_pixels ? 1.0f : 5.0f / 6.0f; }

// Shows as much of the level as it takes to fill a 16:9 screen.
void apply_picture_width()
{
   const int width = settings.wide ? static_cast<int>(SCREEN_HEIGHT * 16.0f / 9.0f / pixel_shape() + 0.5f) : SCREEN_WIDTH;
   if (width != wide_width()) wide_set_width(width);
   wide_set_smooth_motion(settings.smooth_motion);
}

void apply_colours()
{
   colours_use(settings.colour_set);
   if (settings.blend_dots != (wide_new_colours() != 0)) wide_set_new_colours(settings.blend_dots);
}

void draw_picture(float top)
{
   int width = 0, height = 0;
   SDL_GetRenderOutputSize(renderer, &width, &height);
   const float ratio = static_cast<float>(picture_width) / SCREEN_HEIGHT * pixel_shape();
   const float room = static_cast<float>(height) - top;
   const float w = SDL_min(static_cast<float>(width), room * ratio), h = w / ratio;
   const SDL_FRect area = {(static_cast<float>(width) - w) / 2, top + (room - h) / 2, w, h};
   const bool is_fine = settings.smooth_motion && !paused && !fast && video_draw_between(shown_time, fine_picture);
   const int size = is_fine ? FINER : 1;
   SDL_Texture* used_texture = is_fine ? fine_texture : texture;
   SDL_SetTextureScaleMode(used_texture, settings.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
   const SDL_Rect used = {0, 0, picture_width * size, SCREEN_HEIGHT * size};
   SDL_FRect source;
   SDL_RectToFRect(&used, &source);
   SDL_UpdateTexture(used_texture, &used, is_fine ? fine_picture : picture, used.w * 4);
   SDL_RenderTexture(renderer, used_texture, &source, &area);
}

// --- menu bar -----------------------------------------------------------------------------

void game_menu()
{
   if (!ImGui::BeginMenu("Game")) return;
   ImGui::MenuItem("Pause", nullptr, &paused);
   if (ImGui::MenuItem("Quick save", "F8")) quick_save();
   if (ImGui::MenuItem("Quick load", "F12")) quick_load();
   if (ImGui::MenuItem("Rewind 5 seconds")) rewind_seconds(5);
   ImGui::Separator();
   ImGui::TextDisabled("Hold Tab to run faster");
   ImGui::SliderInt("Fast speed", &settings.fast_speed, 2, 10, "%dx");
   ImGui::MenuItem("Skip the start screen", nullptr, &settings.skip_start_screen);
   if (!IN_BROWSER)
   {
      ImGui::Separator();
      if (ImGui::MenuItem("Quit")) running = false;
   }
   ImGui::EndMenu();
}

void cheat_menu()
{
   if (!ImGui::BeginMenu("Cheats")) return;
   if (!cheats_available()) ImGui::TextDisabled("Start or load a game first");
   ImGui::MenuItem("God mode", nullptr, &cheats.god_mode);
   ImGui::MenuItem("Jump again in mid-air", nullptr, &cheats.air_jump);
   ImGui::MenuItem("Walk through walls", nullptr, &cheats.no_clipping);
   ImGui::MenuItem("Endless ammo", nullptr, &cheats.endless_ammo);
   ImGui::MenuItem("Endless lives", nullptr, &cheats.endless_lives);
   ImGui::Separator();
   ImGui::BeginDisabled(!cheats_available());
   if (ImGui::MenuItem("Get all gems")) cheat_give_gems();
   if (ImGui::MenuItem("Get the wetsuit")) cheat_give_wetsuit();
   if (ImGui::BeginMenu("Go to level"))
   {
      for (int level = 1; level <= 18; level++)
         if (ImGui::MenuItem(level_names[level])) cheat_warp(level);
      ImGui::EndMenu();
   }
   ImGui::EndDisabled();
   ImGui::EndMenu();
}

void view_menu()
{
   if (!ImGui::BeginMenu("View")) return;
   bool full = settings.fullscreen;
   if (ImGui::MenuItem("Full screen", "F11", &full)) set_fullscreen(full);
   ImGui::MenuItem("Widescreen 16:9", nullptr, &settings.wide);
   ImGui::MenuItem("Square pixels", nullptr, &settings.square_pixels);
   ImGui::MenuItem("Smooth picture", nullptr, &settings.smooth);
   ImGui::MenuItem("Smooth motion", nullptr, &settings.smooth_motion);
   ImGui::Separator();
   if (ImGui::MenuItem("Save a screenshot")) save_screenshot();
   ImGui::EndMenu();
}

void colour_menu()
{
   if (!ImGui::BeginMenu("Colours")) return;
   colours_menu(settings.colour_set, settings.blend_dots);
   ImGui::Separator();
   ImGui::MenuItem("Blend dotted scenery", nullptr, &settings.blend_dots);
   ImGui::EndMenu();
}

void sound_menu()
{
   if (!ImGui::BeginMenu("Sound")) return;
   if (ImGui::SliderInt("Volume", &settings.volume, 0, 100, "%d %%")) set_volume();
   ImGui::Separator();
   if (ImGui::MenuItem("Original AdLib music", nullptr, !settings.real_instruments)) set_real_instruments(false);
   if (ImGui::MenuItem("Music with real instruments", nullptr, settings.real_instruments)) set_real_instruments(true);
   if (ImGui::MenuItem("Choose instruments...", nullptr, show_instruments, settings.real_instruments)) show_instruments = !show_instruments;
   ImGui::EndMenu();
}

void instrument_window()
{
   if (!show_instruments || !settings.real_instruments) return;
   ImGui::SetNextWindowPos(ImVec2(20, 60), ImGuiCond_FirstUseEver);
   if (ImGui::Begin("Instruments heard so far", &show_instruments, ImGuiWindowFlags_AlwaysAutoResize))
   {
      for (int i = 0; i < band_instrument_count; i++)
      {
         BandInstrument& instrument = band_instruments[i];
         if (!instrument.used) continue;
         ImGui::PushID(i);
         ImGui::SetNextItemWidth(150);
         ImGui::SliderInt("##volume", &instrument.volume, 0, 200, "%d %%");
         if (ImGui::IsItemDeactivatedAfterEdit()) save_instruments();
         ImGui::SameLine();
         if (instrument.program >= DRUMS)
            ImGui::TextUnformatted(instrument.role);
         else
         {
            ImGui::SetNextItemWidth(260);
            if (ImGui::BeginCombo(instrument.role, band_program_name(instrument.program)))
            {
               for (int program = 0; program < 128; program++)
               {
                  ImGui::PushID(program);
                  if (ImGui::Selectable(band_program_name(program), program == instrument.program))
                  {
                     band_change_instrument(i, program);
                     save_instruments();
                  }
                  ImGui::PopID();
               }
               ImGui::EndCombo();
            }
         }
         ImGui::PopID();
      }
      if (ImGui::Button("Clear list")) band_forget_used();
      ImGui::SameLine();
      ImGui::TextDisabled("Changes are heard from the next note");
   }
   ImGui::End();
}

void help_menu()
{
   if (!ImGui::BeginMenu("Controls")) return;
   ImGui::TextUnformatted("Arrows: walk, climb, look\nCtrl: jump\nAlt: pogo stick\nSpace: shoot\nEnter: status\nEsc: game menu\nF1: help");
   ImGui::Separator();
   ImGui::TextUnformatted("Gamepad: stick or d-pad, A jump, B pogo, X shoot,\nY status, Start game menu, LB rewind, RB fast");
   ImGui::TextDisabled(gamepad ? "Gamepad connected" : "No gamepad connected");
   ImGui::Separator();
   if (ImGui::MenuItem("Touch buttons on the screen", nullptr, &settings.touch_buttons))
   {
      touch_release(send_key);
      message_until = 0;  // the hint about the buttons would cover them
   }
   ImGui::EndMenu();
}

void new_interface_frame()
{
   ImGui_ImplSDLRenderer3_NewFrame();
   ImGui_ImplSDL3_NewFrame();
   ImGui::NewFrame();
}

// Returns the height of the menu bar. In full screen it only shows after the mouse moved.
float draw_interface()
{
   new_interface_frame();
   float height = 0;
   const bool menu_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
   const bool shown = !settings.fullscreen || menu_open || SDL_GetTicks() < mouse_moved + 2500;
   if (shown && ImGui::BeginMainMenuBar())
   {
      game_menu();
      cheat_menu();
      view_menu();
      colour_menu();
      sound_menu();
      help_menu();
      if (paused) ImGui::TextColored(ImVec4(1, 0.8f, 0.2f, 1), "Paused");
      height = settings.fullscreen ? 0 : ImGui::GetWindowSize().y;
      ImGui::EndMainMenuBar();
   }
   if (settings.touch_buttons) touch_draw();
   instrument_window();
   colours_window(settings.colour_set);
   if (SDL_GetTicks() < message_until)
   {
      ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x / 2, ImGui::GetIO().DisplaySize.y - 20), ImGuiCond_Always, ImVec2(0.5f, 1));
      ImGui::Begin("message", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings);
      ImGui::TextUnformatted(message);
      ImGui::End();
   }
   if (settings.fullscreen && !shown) SDL_HideCursor(); else SDL_ShowCursor();
   ImGui::Render();
   return height;
}

// Makes the window as large as the picture and the menu bar above it, so that nothing around them stays black.
void fit_window(float menu_height)
{
   static bool done;
   if (done || IN_BROWSER || settings.fullscreen || !menu_height) return;
   done = true;
   int width = 0, height = 0;
   SDL_GetWindowSize(window, &width, &height);
   SDL_Rect room;
   if (width != FIRST_WINDOW_WIDTH || height != FIRST_WINDOW_HEIGHT || !SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &room)) return;
   const float density = SDL_GetWindowPixelDensity(window), ratio = static_cast<float>(wide_width()) / SCREEN_HEIGHT * pixel_shape();
   // Whole multiples keep all pixels equally large. A part of the screen is left for the window's frame.
   int size = 1;
   const auto fits = [&](int times) {
      const float high = static_cast<float>(SCREEN_HEIGHT * times);
      return high * ratio <= static_cast<float>(room.w) * density * 0.95f && high + menu_height <= static_cast<float>(room.h) * density * 0.93f;
   };
   while (fits(size + 1)) size++;
   const float high = static_cast<float>(SCREEN_HEIGHT * size);
   SDL_SetWindowSize(window, static_cast<int>(high * ratio / density + 0.5f), static_cast<int>((high + menu_height) / density + 0.5f));
   SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

void draw()
{
   const float top = draw_interface();
   fit_window(top);
   SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
   SDL_RenderClear(renderer);
   if (memory[0x449] == 0x0D)
      draw_picture(top);
   else
   {
      draw_text_screen();
      SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
   }
   ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
}

// --- controls -----------------------------------------------------------------------------

void read_gamepad()
{
   static const struct { SDL_GamepadButton button; SDL_Scancode key; } buttons[] = {
      {SDL_GAMEPAD_BUTTON_SOUTH, SDL_SCANCODE_LCTRL}, {SDL_GAMEPAD_BUTTON_EAST, SDL_SCANCODE_LALT}, {SDL_GAMEPAD_BUTTON_WEST, SDL_SCANCODE_SPACE},
      {SDL_GAMEPAD_BUTTON_NORTH, SDL_SCANCODE_RETURN}, {SDL_GAMEPAD_BUTTON_START, SDL_SCANCODE_ESCAPE},
      {SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_SCANCODE_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_SCANCODE_DOWN},
      {SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_SCANCODE_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_SCANCODE_RIGHT}};
   static bool held[SDL_arraysize(buttons)], shoulder;
   const int x = gamepad ? SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX) : 0, y = gamepad ? SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY) : 0;
   for (size_t i = 0; i < SDL_arraysize(buttons); i++)
   {
      bool down = gamepad && SDL_GetGamepadButton(gamepad, buttons[i].button);
      if (buttons[i].key == SDL_SCANCODE_UP) down |= y < -16000;
      if (buttons[i].key == SDL_SCANCODE_DOWN) down |= y > 16000;
      if (buttons[i].key == SDL_SCANCODE_LEFT) down |= x < -12000;
      if (buttons[i].key == SDL_SCANCODE_RIGHT) down |= x > 12000;
      if (down != held[i]) send_key(buttons[i].key, held[i] = down);
   }
   const bool left = gamepad && SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
   if (left && !shoulder) rewind_seconds(3);
   shoulder = left;
   fast = SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_TAB] || (gamepad && SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER));
}

void release_all_keys()
{
   for (const auto& entry : key_codes) send_key(entry.key, false);
}

void handle_key(const SDL_KeyboardEvent& key)
{
   if (key.repeat) return;
   switch (key.scancode)
   {
      case SDL_SCANCODE_F8: if (key.down) quick_save(); return;
      case SDL_SCANCODE_F11: if (key.down) set_fullscreen(!settings.fullscreen); return;
      case SDL_SCANCODE_F12: if (key.down) quick_load(); return;
      case SDL_SCANCODE_TAB: return;
      default: send_key(key.scancode, key.down);
   }
}

// Said once, to players who touch the screen and may not know about the buttons.
void suggest_touch_buttons()
{
   static bool said;
   if (!said && !settings.touch_buttons) say("The Controls menu has touch buttons");
   said = true;
}

void handle_events()
{
   SDL_Event event;
   while (SDL_PollEvent(&event))
   {
      if (settings.touch_buttons && touch_event(event, window, send_key)) continue;
      ImGui_ImplSDL3_ProcessEvent(&event);
      switch (event.type)
      {
         case SDL_EVENT_QUIT: running = false; break;
         case SDL_EVENT_MOUSE_MOTION: mouse_moved = SDL_GetTicks(); break;
         case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: handle_key(event.key); break;
         case SDL_EVENT_WINDOW_FOCUS_LOST: touch_release(send_key); release_all_keys(); break;
         case SDL_EVENT_FINGER_DOWN: suggest_touch_buttons(); break;
         case SDL_EVENT_GAMEPAD_ADDED: if (!gamepad) gamepad = SDL_OpenGamepad(event.gdevice.which); break;
         case SDL_EVENT_GAMEPAD_REMOVED:
            if (gamepad && SDL_GetGamepadID(gamepad) == event.gdevice.which) SDL_CloseGamepad(gamepad), gamepad = nullptr;
            break;
      }
   }
   read_gamepad();
}

void start_game()
{
   machine_start(original_folder, save_folder, MachineCallbacks{on_frame, on_adlib, on_speaker});
   started_game = true;
}

// Shown instead of the game until its files are there.
void run_setup_frame()
{
   constexpr ImGuiConfigFlags WITHOUT_MOUSE = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
   ImGui::GetIO().ConfigFlags |= WITHOUT_MOUSE;
   SDL_Event event;
   while (SDL_PollEvent(&event))
   {
      ImGui_ImplSDL3_ProcessEvent(&event);
      if (event.type == SDL_EVENT_QUIT) running = false;
      if (event.type == SDL_EVENT_GAMEPAD_ADDED && !gamepad) gamepad = SDL_OpenGamepad(event.gdevice.which);
      setup_event(event);
   }
   new_interface_frame();
   const bool complete = setup_interface();
   ImGui::Render();
   SDL_RenderClear(renderer);
   ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
   if (!complete) return;
   ImGui::GetIO().ConfigFlags &= ~WITHOUT_MOUSE;
   start_game();
}

void run_one_frame()
{
   static int frames;
   apply_picture_width();
   apply_colours();
   if (!machine_run_frame()) running = false;
   make_sound(clock_now);
   cheats_apply();
   frames++;
   if (settings.skip_start_screen && memory[0x449] != 0x0D && frames % 40 == 0) send_key(SDL_SCANCODE_SPACE, frames % 80 == 0);
   if (frames % REWIND_EVERY == 0 && cheats_available())
      add_rewind_point();
}

// Lets the game catch up with the real time that has passed since the last picture. The screen sets the pace: it may
// show 60, 90 or 144 pictures a second, while the game goes on with its 70.
void follow_the_clock()
{
   constexpr double SECOND = 1000000000, LONGEST_STEP = SECOND / 10;
   static u64 last;
   static double usual_step = SECOND / 60, late;
   const u64 now = SDL_GetTicksNS();
   double step = last ? static_cast<double>(now - last) : 0;
   last = now;
   if (jumped_in_time || step > LONGEST_STEP)
   {
      jumped_in_time = false;
      shown_time = clock_now;
      step = late = 0;
   }
   else
   {
      // Pictures reach the screen evenly, even when this program is woken a little early or late.
      usual_step += (step - usual_step) / 30;
      late += step - usual_step;
      step = usual_step + late / 10;
      late -= late / 10;
   }
   if (paused) return;
   shown_time += static_cast<u64>(SDL_max(step, 0.0) * CLOCK_RATE / SECOND) * static_cast<u64>(fast ? settings.fast_speed : 1);
   while (running && !jumped_in_time && clock_now < shown_time) run_one_frame();
   if (sound && SDL_GetAudioStreamQueued(sound) > SOUND_RATE * 4 / 5) SDL_ClearAudioStream(sound);
}
#ifdef PLAYER_TEST
#include "../tests/player_test.inc"
#endif
#ifdef __EMSCRIPTEN__
// The browser calls this whenever it wants a new picture, and the game catches up with the clock.
void browser_frame()
{
   static u64 settings_checked;
   static int width, height;
   const int page_width = EM_ASM_INT({ return innerWidth; }), page_height = EM_ASM_INT({ return innerHeight; });
   if (page_width != width || page_height != height) SDL_SetWindowSize(window, width = page_width, height = page_height);
   if (!started_game)
   {
      run_setup_frame();
      SDL_RenderPresent(renderer);
      return;
   }
   handle_events();
   follow_the_clock();
   draw();
   SDL_RenderPresent(renderer);
   if (const u64 now = SDL_GetTicksNS(); now > settings_checked + 2000000000)
   {
      // Closing a page gives no reliable last moment, so keep the settings saved all the time.
      static Settings saved;
      if (memcmp(&saved, &settings, sizeof saved)) save_settings();
      saved = settings;
      settings_checked = now;
   }
   if (!running)
   {
      emscripten_cancel_main_loop();
      EM_ASM({ location.reload(); });
   }
}
#endif
}  // namespace

int main(int, char**)
{
   if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return 1;
   if (!SDL_CreateWindowAndRenderer("Keen Memories", FIRST_WINDOW_WIDTH, FIRST_WINDOW_HEIGHT, SDL_WINDOW_RESIZABLE, &window, &renderer)) return 1;
   SDL_snprintf(game_folder, sizeof game_folder, "%sgame", SDL_GetBasePath());
   SDL_snprintf(save_folder, sizeof save_folder, "%ssave", ON_MAC ? SDL_GetPrefPath(nullptr, "Keen Memories") : SDL_GetBasePath());
   SDL_CreateDirectory(save_folder);
   if (IN_BROWSER || ON_MAC)
      SDL_snprintf(original_folder, sizeof original_folder, "%s/game", save_folder);
   else
      SDL_strlcpy(original_folder, game_folder, sizeof original_folder);
   settings.fullscreen = SDL_getenv("SteamDeck") != nullptr;  // until the player chooses otherwise
   load_settings();
   if (IN_BROWSER) settings.fullscreen = false;  // a page may only do this after a click
   if (settings.fullscreen) set_fullscreen(true);
   texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, WIDEST, SCREEN_HEIGHT);
   fine_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, WIDEST * FINER, SCREEN_HEIGHT * FINER);
   SDL_SetRenderVSync(renderer, 1);
   const SDL_AudioSpec format = {SDL_AUDIO_S16, 2, SOUND_RATE};
   sound = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, nullptr, nullptr);
   if (sound) SDL_ResumeAudioStreamDevice(sound);
   set_volume();
   OPL3_Reset(&adlib, SOUND_RATE);

   ImGui::CreateContext();
   ImGui::GetIO().IniFilename = nullptr;
   ImGui::GetStyle().FontScaleDpi = SDL_max(1.0f, SDL_GetWindowDisplayScale(window));
   set_interface_style();
   ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
   ImGui_ImplSDLRenderer3_Init(renderer);

   load_instruments();
   colours_load(in_save_folder("colours.ini"));
   if (settings.real_instruments) set_real_instruments(true);
   fail_handler = on_fail;
   if (game_files_complete(original_folder))
      start_game();
   else
      setup_start(window, original_folder, save_folder);

#ifdef __EMSCRIPTEN__
   emscripten_set_main_loop(browser_frame, 0, true);
#endif
   while (running && !started_game)
   {
      run_setup_frame();
#ifdef PLAYER_TEST
      setup_test_step();
#endif
      SDL_RenderPresent(renderer);
      SDL_Delay(10);
   }
   while (running)
   {
      const u64 start = SDL_GetTicksNS();
      handle_events();
#ifdef PLAYER_TEST
      player_test_step();
#endif
      follow_the_clock();
      draw();
#ifdef PLAYER_TEST
      player_test_picture();
#endif
      SDL_RenderPresent(renderer);
      // Some screens do not make the program wait, for example while the window is hidden.
      constexpr u64 SHORTEST = 1000000000 / 250;
      if (const u64 took = SDL_GetTicksNS() - start; took < SHORTEST) SDL_DelayPrecise(SHORTEST - took);
   }
   save_settings();
   if (settings.real_instruments) save_instruments();
   SDL_Quit();
   return 0;
}
