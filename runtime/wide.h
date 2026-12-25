// The 16:9 picture: draws the level beyond the left and right edge of the original screen.
#pragma once
#include "machine.h"

void wide_set_width(int width);  // SCREEN_WIDTH is the original picture
int wide_width(void);
void wide_set_new_colours(int on);  // see blend.h
int wide_new_colours(void);
int wide_is_used(void);  // otherwise the original picture is shown as it is

void wide_remember_level(void);  // the game has asked the card to show a new picture
void wide_picture_shown(void);   // the card now shows that picture

// Takes the original picture as colour numbers and writes the finished one, wide_width() x SCREEN_HEIGHT.
// Numbers above 15 are new colours.
void wide_compose(const u8* original, u16* finished);
