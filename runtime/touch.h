// Buttons on the screen for tablets and phones.
#pragma once
#include <SDL3/SDL.h>

using TouchKey = void (*)(SDL_Scancode key, bool down);

// Takes the event when it belongs to a button. Everything else, like a tap on the menu, stays with the interface.
bool touch_event(const SDL_Event& event, SDL_Window* window, TouchKey send_key);
void touch_release(TouchKey send_key);
void touch_draw();  // between the start and the end of an interface frame
