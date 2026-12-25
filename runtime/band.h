// Plays the music with sampled instruments: it listens to what the game writes to the AdLib chip.
#pragma once

extern "C"
{
#include "machine.h"
}

struct BandInstrument
{
   const char* sound;  // fingerprint of the AdLib sound's registers
   const char* role;
   int program;        // General MIDI program, or DRUMS + key, or HAND_DRUMS
   int octave;
   float gain;         // decibels, brings the instrument to the loudness of the AdLib sound
   float pan;          // 0 left, 1 right
   int volume;         // chosen by the player, percent
   bool used;          // heard since the last call of band_forget_used
};

constexpr int DRUMS = 1000, HAND_DRUMS = 2000;
extern BandInstrument band_instruments[];
extern const int band_instrument_count;

bool band_load(const char* sound_font, int rate);
bool band_loaded();
const char* band_program_name(int program);
void band_change_instrument(int number, int program);
void band_forget_used();
// Takes one register write. Returns true when the band plays this note, so the chip must stay silent.
bool band_write(const u8* registers, u8 index, u8 value);
void band_silence();
void band_render(float* stereo, int count);  // adds to the buffer
