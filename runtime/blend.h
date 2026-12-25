// The colours EGA did not have. The artists mixed them from dots of two or three of the 16 colours.
// This finds such patterns and gives them the colour they stand for.
#pragma once
#include "cpu.h"

enum { MOST_COLOURS = 1024 };  // the 16 original ones come first

// Takes a picture of colour numbers from 0 to 15, at most 48 x 48. Writes its middle, without BLEND_REACH pixels at each side,
// with new colour numbers where a pattern was.
enum { BLEND_REACH = 16 };
void blend_patterns(const u8* picture, int width, int height, u16* result);

// All colours, original and new, for the current palette.
const u32* blend_palette(const u32 original[16]);
