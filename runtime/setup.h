// The first screen when the original game is missing: gets it from the internet or from the player's own copy.
#pragma once
#include <SDL3/SDL.h>

void setup_start(SDL_Window* window, const char* game_folder, const char* save_folder);
void setup_event(const SDL_Event& event);
bool setup_interface();  // to be called between ImGui's NewFrame and Render, returns true once the game is there
