#include "cheats.h"
extern "C"
{
#include "machine.h"
#include "program.h"
}

namespace
{
// Offsets in the game's data segment.
enum
{
   DATA_SEGMENT = LOAD_SEGMENT + 0x2EE7,
   AMMO = 0x7A58, WETSUIT = 0x7A5C, GEMS = 0x7A60, LEVEL = 0x7A68, LIVES = 0x7A6A, EXIT_STATE = 0x7A70,
   PLAYER = 0xA7D6, CLIPPING_IN_OBJECT = 6,
   GOD_MODE = 0xC629, JUMP_CHEAT = 0xC62B, IN_GAME = 0xC631,
   EXIT_WARPED = 4
};

u16 get(int offset) { return rd16(DATA_SEGMENT, static_cast<u16>(offset)); }
void set(int offset, int value) { wr16(DATA_SEGMENT, static_cast<u16>(offset), static_cast<u16>(value)); }
int clipping() { return get(PLAYER) + CLIPPING_IN_OBJECT; }
}

Cheats cheats;

const char* const level_names[19] = {
   "Shadowlands", "1  Border Village", "2  Slug Village", "3  The Perilous Pit", "4  Cave of the Descendents", "5  Chasm of Chills",
   "6  Crystalus", "7  Hillville", "8  Sand Yego", "9  Miragia", "10  Lifewater Oasis", "11  Pyramid of the Moons", "12  Pyramid of Shadows",
   "13  Pyramid of the Gnosticene Ancients", "14  Pyramid of the Forbidden", "15  Isle of Tar", "16  Isle of Fire", "17  Well of Wishes",
   "18  Bean-with-Bacon Megarocket"};

bool cheats_available() { return memory[0x449] == 0x0D && get(IN_GAME) != 0; }

void cheat_give_gems()
{
   for (int i = 0; i < 4; i++) set(GEMS + 2 * i, 1);
}

void cheat_give_wetsuit() { set(WETSUIT, 1); }

void cheat_warp(int level)
{
   set(LEVEL, level);
   set(EXIT_STATE, EXIT_WARPED);
}

void cheats_apply()
{
   static Cheats before;
   if (!cheats_available()) return;
   if (cheats.god_mode || before.god_mode) set(GOD_MODE, cheats.god_mode);
   if (cheats.air_jump || before.air_jump) set(JUMP_CHEAT, cheats.air_jump);
   if (cheats.no_clipping || before.no_clipping) set(clipping(), !cheats.no_clipping);
   if (cheats.endless_ammo && get(AMMO) < 99) set(AMMO, 99);
   if (cheats.endless_lives && get(LIVES) < 9) set(LIVES, 9);
   before = cheats;
}
