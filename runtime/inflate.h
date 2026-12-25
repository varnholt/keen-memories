// Unpacks the "deflate" data that zip archives hold.
#pragma once
#include "cpu.h"

// Returns 1 when the data fills the given space exactly.
int inflate(const u8* packed, size_t packed_size, u8* to, size_t size);
