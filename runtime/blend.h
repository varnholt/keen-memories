// The colours EGA did not have. The artists mixed them from dots of two or three of the 16 colours.
// This reads the dots as light and shadow, between the lines that were drawn, and gives every mixture a colour of its own.
#pragma once
#include "cpu.h"

enum { MOST_COLOURS = 4096 };  // the 16 original ones come first

// Takes a picture of colour numbers from 0 to 15, at most 48 x 48. Writes its middle, without BLEND_REACH pixels at each side,
// with new colour numbers where dots were. No pixel further away than BLEND_REACH matters, so neighbouring pictures fit together.
enum { BLEND_REACH = 16 };
void blend_patterns(const u8* picture, int width, int height, u16* result);

// All colours, original and new, for the current palette.
const u32* blend_palette(const u32 original[16]);
