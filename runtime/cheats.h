// Cheats that switch the same variables as the game's own hidden debug keys.
#pragma once

extern const char* const level_names[19];

// Switches chosen by the player. The game resets some of these values itself, so they are applied every frame.
struct Cheats
{
   bool god_mode, air_jump, no_clipping, endless_ammo, endless_lives;
};
extern Cheats cheats;

bool cheats_available();
void cheat_give_gems();
void cheat_give_wetsuit();
void cheat_warp(int level);
void cheats_apply();  // call once a frame
