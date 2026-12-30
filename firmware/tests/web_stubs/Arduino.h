#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <chrono>
#include <thread>
inline uint32_t millis(){return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
inline uint32_t micros(){return uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
inline struct EspMock{uint64_t getEfuseMac(){return 0xaabbccddeeffULL;}uint32_t getFreePsram(){return 4000000;}uint32_t getPsramSize(){return 8000000;}}ESP;
