// The 16:9 picture: draws the level beyond the left and right edge of the original screen.
#pragma once
#include "machine.h"

void wide_set_width(int width);  // SCREEN_WIDTH is the original picture
int wide_width(void);

void wide_remember_level(void);  // the game has asked the card to show a new picture
void wide_picture_shown(void);   // the card now shows that picture

// Takes the original picture as colour numbers and writes the finished one, wide_width() x SCREEN_HEIGHT.
void wide_compose(const u8* original, u8* finished);
