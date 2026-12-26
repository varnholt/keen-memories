#include "touch.h"
#include "imgui.h"

namespace
{
struct Button
{
   const char* text;
   SDL_Scancode key;
   float right, up;  // distance from the lower right corner, in button sizes
   float size;
};

// Jump, pogo and shoot lie under the right thumb. The rest is out of the way.
const Button BUTTONS[] = {
   {"Jump", SDL_SCANCODE_LCTRL, 1.3f, 1.5f, 1.0f},
   {"Pogo", SDL_SCANCODE_LALT, 3.4f, 1.3f, 0.9f},
   {"Shoot", SDL_SCANCODE_SPACE, 1.5f, 3.6f, 0.9f},
   {"Enter", SDL_SCANCODE_RETURN, 3.4f, 3.4f, 0.7f},
   {"Esc", SDL_SCANCODE_ESCAPE, 1.1f, 5.4f, 0.6f},
   {"Yes", SDL_SCANCODE_Y, 2.7f, 5.2f, 0.6f},  // the game asks before it ends or replaces a game
};
constexpr int BUTTON_COUNT = SDL_arraysize(BUTTONS);
constexpr int PAD = BUTTON_COUNT;
constexpr float PAD_SIZE = 2.0f, PAD_MARGIN = 2.3f, PAD_CENTER = 0.35f;
const SDL_Scancode DIRECTIONS[] = {SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN};

struct Finger
{
   SDL_FingerID id;
   int control;  // a button, or PAD
   ImVec2 at;
};
constexpr int MOST_FINGERS = 10;
Finger fingers[MOST_FINGERS];
int finger_count;
bool button_held[BUTTON_COUNT], direction_held[SDL_arraysize(DIRECTIONS)];

float unit(ImVec2 screen) { return SDL_clamp(SDL_min(screen.x, screen.y) * 0.1f, 26.0f, 70.0f); }

ImVec2 pad_place(ImVec2 screen) { return ImVec2(PAD_MARGIN * unit(screen), screen.y - PAD_MARGIN * unit(screen)); }

ImVec2 button_place(const Button& button, ImVec2 screen)
{
   return ImVec2(screen.x - button.right * unit(screen), screen.y - button.up * unit(screen));
}

bool is_near(ImVec2 a, ImVec2 b, float distance)
{
   return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) <= distance * distance;
}

// The button or pad at a place, or -1.
int control_at(ImVec2 place, ImVec2 screen)
{
   for (int i = 0; i < BUTTON_COUNT; i++)
      if (is_near(place, button_place(BUTTONS[i], screen), BUTTONS[i].size * unit(screen))) return i;
   return is_near(place, pad_place(screen), PAD_SIZE * unit(screen)) ? PAD : -1;
}

void change(bool& held, bool down, SDL_Scancode key, TouchKey send_key)
{
   if (held != down) send_key(key, held = down);
}

void apply_fingers(ImVec2 screen, TouchKey send_key)
{
   bool buttons[BUTTON_COUNT] = {}, directions[SDL_arraysize(DIRECTIONS)] = {};
   for (int i = 0; i < finger_count; i++)
   {
      if (fingers[i].control != PAD)
      {
         buttons[fingers[i].control] = true;
         continue;
      }
      const ImVec2 center = pad_place(screen);
      const float x = fingers[i].at.x - center.x, y = fingers[i].at.y - center.y;
      if (is_near(fingers[i].at, center, PAD_CENTER * unit(screen))) continue;
      // Eight directions: a slanted push counts for both.
      constexpr float SLANT = 0.41f;  // tangent of 22.5 degrees
      directions[0] |= x < 0 && -x > SLANT * SDL_fabsf(y);
      directions[1] |= x > 0 && x > SLANT * SDL_fabsf(y);
      directions[2] |= y < 0 && -y > SLANT * SDL_fabsf(x);
      directions[3] |= y > 0 && y > SLANT * SDL_fabsf(x);
   }
   for (int i = 0; i < BUTTON_COUNT; i++) change(button_held[i], buttons[i], BUTTONS[i].key, send_key);
   for (size_t i = 0; i < SDL_arraysize(DIRECTIONS); i++) change(direction_held[i], directions[i], DIRECTIONS[i], send_key);
}

Finger* find_finger(SDL_FingerID id)
{
   for (int i = 0; i < finger_count; i++)
      if (fingers[i].id == id) return &fingers[i];
   return nullptr;
}

void draw_text(ImDrawList* list, ImVec2 center, const char* text)
{
   const ImVec2 size = ImGui::CalcTextSize(text);
   list->AddText(ImVec2(center.x - size.x / 2, center.y - size.y / 2), IM_COL32(255, 255, 255, 220), text);
}

ImU32 fill_color(bool held) { return held ? IM_COL32(61, 138, 242, 170) : IM_COL32(40, 44, 54, 120); }
}  // namespace

bool touch_event(const SDL_Event& event, SDL_Window* window, TouchKey send_key)
{
   int width = 0, height = 0;
   SDL_GetWindowSize(window, &width, &height);
   const ImVec2 screen(static_cast<float>(width), static_cast<float>(height));
   switch (event.type)
   {
      // SDL also reports the first finger as a mouse, just before the finger itself.
      case SDL_EVENT_MOUSE_MOTION:
         return event.motion.which == SDL_TOUCH_MOUSEID && (finger_count || control_at(ImVec2(event.motion.x, event.motion.y), screen) >= 0);
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
         return event.button.which == SDL_TOUCH_MOUSEID && (finger_count || control_at(ImVec2(event.button.x, event.button.y), screen) >= 0);
      case SDL_EVENT_FINGER_DOWN:
      {
         const ImVec2 at(event.tfinger.x * screen.x, event.tfinger.y * screen.y);
         const int control = control_at(at, screen);
         if (control < 0 || finger_count == MOST_FINGERS) return false;
         fingers[finger_count++] = {event.tfinger.fingerID, control, at};
         break;
      }
      case SDL_EVENT_FINGER_MOTION:
      {
         Finger* finger = find_finger(event.tfinger.fingerID);
         if (!finger) return false;
         finger->at = ImVec2(event.tfinger.x * screen.x, event.tfinger.y * screen.y);
         // The thumb may slide from one button to the next. The pad keeps its finger until it is lifted.
         const int control = control_at(finger->at, screen);
         if (finger->control != PAD && control >= 0 && control != PAD) finger->control = control;
         break;
      }
      case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED:
      {
         Finger* finger = find_finger(event.tfinger.fingerID);
         if (!finger) return false;
         *finger = fingers[--finger_count];
         break;
      }
      default: return false;
   }
   apply_fingers(screen, send_key);
   return true;
}

void touch_release(TouchKey send_key)
{
   finger_count = 0;
   apply_fingers(ImGui::GetIO().DisplaySize, send_key);
}

void touch_draw()
{
   const ImVec2 screen = ImGui::GetIO().DisplaySize;
   const float size = unit(screen);
   ImDrawList* list = ImGui::GetBackgroundDrawList();
   constexpr ImU32 EDGE = IM_COL32(255, 255, 255, 110);
   const ImVec2 pad = pad_place(screen);
   list->AddCircleFilled(pad, PAD_SIZE * size, fill_color(false));
   list->AddCircle(pad, PAD_SIZE * size, EDGE, 0, 2);
   const ImVec2 ways[] = {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1)};
   for (size_t i = 0; i < SDL_arraysize(ways); i++)
   {
      const ImVec2 way = ways[i], tip(pad.x + way.x * 1.65f * size, pad.y + way.y * 1.65f * size);
      const ImVec2 base(pad.x + way.x * 1.0f * size, pad.y + way.y * 1.0f * size), wide(way.y * 0.5f * size, way.x * 0.5f * size);
      list->AddTriangleFilled(tip, ImVec2(base.x + wide.x, base.y + wide.y), ImVec2(base.x - wide.x, base.y - wide.y),
         direction_held[i] ? IM_COL32(61, 138, 242, 230) : IM_COL32(255, 255, 255, 150));
   }
   for (int i = 0; i < BUTTON_COUNT; i++)
   {
      const ImVec2 place = button_place(BUTTONS[i], screen);
      list->AddCircleFilled(place, BUTTONS[i].size * size, fill_color(button_held[i]));
      list->AddCircle(place, BUTTONS[i].size * size, EDGE, 0, 2);
      draw_text(list, place, BUTTONS[i].text);
   }
}
