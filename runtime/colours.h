// The colours of the picture: ready-made sets, and one the player can edit.
#pragma once

// Changes the player's choice when the menu or the editor is used.
void colours_menu(int& chosen_set, bool& blend_dots);
void colours_window(int& chosen_set);

void colours_load(const char* path);  // the player's own set, saved to the same file after each change
void colours_use(int chosen_set);
