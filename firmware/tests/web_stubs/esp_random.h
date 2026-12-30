#pragma once
#include <stdint.h>
// Deterministic and distinct values only for the host tests; firmware uses ESP hardware RNG.
inline uint32_t esp_random(){static uint32_t next=0x12345678u;next=next*1664525u+1013904223u;return next;}
