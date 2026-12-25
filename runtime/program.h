// The original program file: unpacked straight into the machine's memory.
#pragma once
#include "cpu.h"

enum { LOAD_SEGMENT = 0x210 };

// Also sets the registers to where the program starts. Returns 0 when the file is damaged or not packed with LZEXE.
int program_load(const u8* file, size_t size);
