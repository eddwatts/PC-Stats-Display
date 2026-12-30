#pragma once
#include <cstdlib>
#define MALLOC_CAP_INTERNAL 4
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_SPIRAM 1
inline void* heap_caps_malloc(size_t n,unsigned){return std::malloc(n);}
inline size_t heap_caps_get_free_size(unsigned){return 4000000;}
inline size_t heap_caps_get_largest_free_block(unsigned){return 1000000;}
inline size_t heap_caps_get_minimum_free_size(unsigned){return 100000;}
