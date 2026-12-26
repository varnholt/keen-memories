// The 16:9 picture: draws the level beyond the left and right edge of the original screen.
#pragma once
#include "machine.h"

void wide_set_width(int width);  // SCREEN_WIDTH is the original picture
int wide_width(void);
void wide_set_new_colours(int on);  // see blend.h
int wide_new_colours(void);
void wide_set_smooth_motion(int on);
int wide_is_used(void);  // otherwise the original picture is shown as it is

void wide_remember_level(void);  // the game has asked the card to show a new picture
void wide_picture_shown(u64 time);  // the card now shows that picture

// Takes the original picture as colour numbers and writes the finished one, wide_width() x SCREEN_HEIGHT.
// Numbers above 15 are new colours.
void wide_compose(const u8* original, u16* finished);

// Draws the level as it is between two pictures of the game, FINER times larger in both directions.
// Returns 0 when the level is not in plain view, then the normal picture is the one to show.
int wide_compose_between(u64 time, u16* finished);
