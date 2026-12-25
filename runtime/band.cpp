#include "band.h"
#define TSF_IMPLEMENTATION
#include "tsf.h"
#include <math.h>

BandInstrument band_instruments[] = {
#include "band_instruments.inc"
};
const int band_instrument_count = sizeof band_instruments / sizeof band_instruments[0];

namespace
{
constexpr int CHANNELS = 9;
constexpr int MODULATOR[CHANNELS] = {0, 1, 2, 8, 9, 10, 16, 17, 18};
constexpr float BEND_RANGE = 24;

struct Voice
{
   BandInstrument* instrument;
   int key;
   float pitch;
   int samples_left;  // until the note is let go, -1 while it is held
};

template <typename T>
T smaller(T a, T b)
{
   return a < b ? a : b;
}

tsf* font;
int sample_rate;
Voice voices[CHANNELS];

// A small hall: four echoes that feed themselves, then two that blur them, for each side.
struct Echo
{
   float line[2400];
   int length, at;
   float comb(float in, float feedback)
   {
      const float out = line[at];
      line[at] = in + out * feedback;
      at = (at + 1) % length;
      return out;
   }
   float blur(float in)
   {
      const float old = line[at];
      line[at] = in + old * 0.5f;
      at = (at + 1) % length;
      return old - in;
   }
};
Echo combs[2][4], blurs[2][2];

void reset_hall()
{
   static const int comb_lengths[4] = {1259, 1339, 1441, 1599}, blur_lengths[2] = {627, 254};
   memset(combs, 0, sizeof combs);
   memset(blurs, 0, sizeof blurs);
   for (int side = 0; side < 2; side++)
   {
      for (int i = 0; i < 4; i++) combs[side][i].length = comb_lengths[i] + side * 26;
      for (int i = 0; i < 2; i++) blurs[side][i].length = blur_lengths[i] + side * 26;
   }
}

// Tells sounds apart without knowing what they are.
u32 fingerprint(const u8 (&registers)[8])
{
   char text[24];
   snprintf(text, sizeof text, "%02x%02x%02x%02x-%02x%02x%02x-%02x", registers[0], registers[1], registers[2], registers[3], registers[4],
            registers[5], registers[6], registers[7]);
   u32 result = 2166136261u;
   for (const char* at = text; *at; at++) result = (result ^ static_cast<u8>(*at)) * 16777619u;
   return result;
}

BandInstrument* find_instrument(const u8* r, int channel)
{
   const int m = MODULATOR[channel], c = m + 3;
   const u8 registers[8] = {r[0x20 + m], r[0x40 + m], r[0x60 + m], r[0x80 + m], r[0x20 + c], r[0x60 + c], r[0x80 + c], r[0xC0 + channel]};
   char sound[9];
   snprintf(sound, sizeof sound, "%08x", fingerprint(registers));
   for (BandInstrument& instrument : band_instruments)
      if (!strcmp(instrument.sound, sound)) return &instrument;
   return nullptr;
}

float pitch_of(const u8* r, int channel)
{
   const int number = (r[0xB0 + channel] & 3) << 8 | r[0xA0 + channel];
   const float frequency = static_cast<float>(number) * 49716.0f / static_cast<float>(1 << (20 - (r[0xB0 + channel] >> 2 & 7)));
   return frequency > 0 ? 69 + 12 * log2f(frequency / 440) : 0;
}

void set_volume(const u8* r, int channel)
{
   const BandInstrument& instrument = *voices[channel].instrument;
   const float level = static_cast<float>(r[0x43 + MODULATOR[channel]] & 63) * -0.75f + instrument.gain;
   tsf_channel_set_volume(font, channel, powf(10, level / 20) * static_cast<float>(instrument.volume) / 100);
}

int hand_drum(float pitch)
{
   static const struct { float below; int key; } drums[] = {{40, 36}, {48, 45}, {54, 48}, {60, 64}, {66, 63}, {72, 61}};
   for (const auto& drum : drums)
      if (pitch < drum.below) return drum.key;
   return 60;
}

void let_go(int channel)
{
   Voice& voice = voices[channel];
   // Drums ring until they are over, whatever the length of the note.
   if (voice.instrument && voice.instrument->program < DRUMS) tsf_channel_note_off(font, channel, voice.key);
   voice.instrument = nullptr;
}

void start(const u8* r, int channel, BandInstrument* instrument)
{
   let_go(channel);
   Voice& voice = voices[channel];
   const bool drum = instrument->program >= DRUMS;
   voice.instrument = instrument;
   instrument->used = true;
   voice.pitch = pitch_of(r, channel);
   voice.samples_left = -1;
   voice.key = static_cast<int>(lroundf(voice.pitch)) + 12 * instrument->octave;
   if (instrument->program == HAND_DRUMS) voice.key = hand_drum(voice.pitch - 12);
   else if (drum) voice.key = instrument->program - DRUMS;
   if (voice.key < 0 || voice.key > 127) return;
   tsf_channel_set_presetnumber(font, channel, drum ? 0 : instrument->program, drum);
   tsf_channel_set_pan(font, channel, instrument->pan);
   tsf_channel_set_pitchwheel(font, channel, 8192);
   set_volume(r, channel);
   tsf_channel_note_on(font, channel, voice.key, 0.8f);
}

void bend(const u8* r, int channel)
{
   Voice& voice = voices[channel];
   const float by = pitch_of(r, channel) - voice.pitch;
   if (voice.instrument->program >= DRUMS || fabsf(by) > BEND_RANGE) return;
   tsf_channel_set_pitchwheel(font, channel, smaller(16383, 8192 + static_cast<int>(by / BEND_RANGE * 8192)));
}

// Many notes are only tapped and then fade out slowly on the chip. Hold the real instrument for about as long.
int fade_samples(const u8* r, int channel)
{
   const int rate = r[0x83 + MODULATOR[channel]] & 15;
   return static_cast<int>(smaller(1.0f, 0.25f * powf(2, static_cast<float>(5 - rate))) * static_cast<float>(sample_rate));
}
}  // namespace

bool band_load(const char* sound_font, int rate)
{
   if (font) return true;
   font = tsf_load_filename(sound_font);
   if (!font) return false;
   sample_rate = rate;
   tsf_set_output(font, TSF_STEREO_INTERLEAVED, rate, 3);  // the chip leaves plenty of headroom
   tsf_set_max_voices(font, 96);
   band_silence();
   return true;
}

bool band_loaded() { return font != nullptr; }

const char* band_program_name(int program)
{
   const char* name = font ? tsf_bank_get_presetname(font, 0, program) : nullptr;
   return name ? name : "?";
}

void band_change_instrument(int number, int program) { band_instruments[number].program = program; }

void band_forget_used()
{
   for (BandInstrument& instrument : band_instruments) instrument.used = false;
}

bool band_write(const u8* r, u8 index, u8 value)
{
   const int channel = index & 15;
   // Channel 0 belongs to the sound effects.
   if (index >= 0xB1 && index <= 0xB8)
   {
      Voice& voice = voices[channel];
      if (!(value & 32))
      {
         if (voice.instrument && voice.samples_left < 0) voice.samples_left = fade_samples(r, channel);
         return false;
      }
      if (voice.instrument && voice.samples_left < 0)
      {
         bend(r, channel);
         return true;
      }
      BandInstrument* instrument = find_instrument(r, channel);
      if (instrument) start(r, channel, instrument);
      return instrument != nullptr;
   }
   for (int i = 1; i < CHANNELS; i++)
   {
      if (!voices[i].instrument) continue;
      if (index == 0xA0 + i && voices[i].samples_left < 0) bend(r, i);
      if (index == 0x43 + MODULATOR[i]) set_volume(r, i);
   }
   return false;
}

void band_silence()
{
   if (!font) return;
   memset(voices, 0, sizeof voices);
   for (int channel = 0; channel < CHANNELS; channel++)
   {
      tsf_channel_set_presetnumber(font, channel, 0, 0);
      tsf_channel_set_pitchrange(font, channel, BEND_RANGE);
      tsf_channel_sounds_off_all(font, channel);
   }
   reset_hall();
}

void band_render(float* stereo, int count)
{
   for (int channel = 1; channel < CHANNELS; channel++)
   {
      Voice& voice = voices[channel];
      if (voice.instrument && voice.samples_left >= 0 && (voice.samples_left -= count) < 0) let_go(channel);
   }
   static float dry[2 * 1024];
   for (int done = 0; done < count;)
   {
      const int n = smaller(count - done, 1024);
      tsf_render_float(font, dry, n, 0);
      for (int i = 0; i < n; i++)
      {
         const float in = (dry[2 * i] + dry[2 * i + 1]) * 0.12f;
         for (int side = 0; side < 2; side++)
         {
            float wet = 0;
            for (Echo& echo : combs[side]) wet += echo.comb(in, 0.78f);
            for (Echo& echo : blurs[side]) wet = echo.blur(wet);
            stereo[2 * (done + i) + side] += dry[2 * i + side] + wet * 0.35f;
         }
      }
      done += n;
   }
}
