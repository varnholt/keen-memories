#include "colours.h"
extern "C"
{
#include "machine.h"
}
#include "imgui.h"
#include <SDL3/SDL.h>

namespace
{
constexpr int COLOURS = 16;
constexpr int PER_ROW = 8;

struct ColourSet
{
   const char* name;
   u32 colours[COLOURS];
};

// In the order of the EGA card. The first set is the card's own.
constexpr ColourSet ready_made[] = {
   {"Original EGA", {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                     0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF}},
   {"Rich", {0x06060C, 0x1430A8, 0x1CA634, 0x109CB0, 0xB42012, 0xA8249A, 0xCA6A14, 0xAAA8A2,
             0x54545A, 0x4A6CDC, 0x60DC4C, 0x68D4F8, 0xF46C4C, 0xF068DE, 0xFFD648, 0xFCFAF0}},
   {"Soft", {0x08080E, 0x1E2C70, 0x268434, 0x248C96, 0x88221C, 0x8C2882, 0xA6622C, 0xA4A29C,
             0x565456, 0x5268BE, 0x68CE54, 0x78D6F0, 0xE87054, 0xE86ED6, 0xF6D05C, 0xF8F6EC}},
   {"VGA", {0x08060E, 0x16287C, 0x248C2C, 0x188496, 0x9E221A, 0x922888, 0xBA6E2A, 0xB0A89E,
            0x585256, 0x547AE0, 0x88DA48, 0x70D0F6, 0xF2744C, 0xEE6CDC, 0xFCD854, 0xFCFAF0}},
};
// The numbers of the sets are saved in the player's settings. Number 3 was the player's own set before VGA came.
constexpr int READY_MADE = SDL_arraysize(ready_made), ORIGINAL = 0, OWN = 3, VGA = 4, FIRST_OWN = 1;
constexpr int menu_order[] = {ORIGINAL, 1, 2, VGA, OWN};

const char* const colour_names[COLOURS] = {"Black", "Blue", "Green", "Cyan", "Red", "Magenta", "Brown", "Light grey",
   "Dark grey", "Light blue", "Light green", "Light cyan", "Light red", "Light magenta", "Yellow", "White"};

ColourSet own = {"My own", {}};
char own_path[1200];
bool show_editor;

const ColourSet& set_at(int index) { return index >= 0 && index < OWN ? ready_made[index] : index == VGA ? ready_made[READY_MADE - 1] : own; }

void copy_to_own(int index) { SDL_memcpy(own.colours, ready_made[index].colours, sizeof own.colours); }

void save_own()
{
   char text[400] = "";
   for (int i = 0; i < COLOURS; i++)
   {
      char line[20];
      SDL_snprintf(line, sizeof line, "c%d=%06X\n", i, own.colours[i]);
      SDL_strlcat(text, line, sizeof text);
   }
   SDL_SaveFile(own_path, text, SDL_strlen(text));
}

// Returns true once a change is finished, not at every step of dragging.
bool edit_colour(int index)
{
   u32& colour = own.colours[index];
   ImVec4 value = ImGui::ColorConvertU32ToFloat4(IM_COL32(colour >> 16 & 0xFF, colour >> 8 & 0xFF, colour & 0xFF, 255));
   if (ImGui::ColorEdit3(colour_names[index], &value.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel))
   {
      const auto part = [](float amount) { return static_cast<u32>(amount * 255 + 0.5f); };
      colour = part(value.x) << 16 | part(value.y) << 8 | part(value.z);
   }
   const bool finished = ImGui::IsItemDeactivatedAfterEdit();
   ImGui::SetItemTooltip("%s", colour_names[index]);
   return finished;
}
}  // namespace

void colours_menu(int& chosen_set, bool& blend_dots)
{
   for (const int i : menu_order)
   {
      if (!ImGui::MenuItem(set_at(i).name, nullptr, chosen_set == i)) continue;
      chosen_set = i;
      if (i == VGA || i == ORIGINAL) blend_dots = i == VGA;  // the dots are half of either look
   }
   if (ImGui::MenuItem("Edit my own...", nullptr, show_editor))
   {
      show_editor = !show_editor;
      if (show_editor) chosen_set = OWN;
   }
}

void colours_window(int& chosen_set)
{
   if (!show_editor) return;
   ImGui::SetNextWindowPos(ImVec2(20, 60), ImGuiCond_FirstUseEver);
   if (ImGui::Begin("My own colours", &show_editor, ImGuiWindowFlags_AlwaysAutoResize))
   {
      bool changed = false;
      ImGui::TextDisabled("Click a colour to change it");
      for (int i = 0; i < COLOURS; i++)
      {
         if (i % PER_ROW) ImGui::SameLine();
         changed |= edit_colour(i);
      }
      ImGui::Separator();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Start again from");
      for (int i = 0; i < READY_MADE; i++)
      {
         ImGui::SameLine();
         if (!ImGui::Button(ready_made[i].name)) continue;
         copy_to_own(i);
         changed = true;
      }
      if (changed) save_own();
      if (chosen_set != OWN && ImGui::Button("Show my own colours in the game")) chosen_set = OWN;
   }
   ImGui::End();
}

void colours_load(const char* path)
{
   SDL_strlcpy(own_path, path, sizeof own_path);
   copy_to_own(FIRST_OWN);
   char* text = static_cast<char*>(SDL_LoadFile(path, nullptr));
   if (!text) return;
   for (int i = 0; i < COLOURS; i++)
   {
      char key[8];
      SDL_snprintf(key, sizeof key, "c%d=", i);
      if (const char* at = SDL_strstr(text, key)) own.colours[i] = static_cast<u32>(SDL_strtoul(at + SDL_strlen(key), nullptr, 16)) & 0xFFFFFF;
   }
   SDL_free(text);
}

void colours_use(int chosen_set) { video_set_colours(set_at(chosen_set).colours); }
