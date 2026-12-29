#pragma once
// ---- Guition JC4827W543 N / R / C shared LCD pinout ----
// Confirmed against two independent sources: Arduino_GFX's ESP32_4827A043_QSPI profile
// and the ESPHome device page (devices.esphome.io/devices/guition-jc4827543c).
// Display NV3041A 480x272 IPS on QSPI
#define LCD_CS    45
#define LCD_SCK   47
#define LCD_D0    21
#define LCD_D1    48
#define LCD_D2    40
#define LCD_D3    39
#define LCD_BL     1
#define LCD_QSPI_HZ 40000000  // Arduino_GFX default; ESPHome runs this panel at 20 MHz — drop to that if you see noise
#define LCD_W    480
#define LCD_H    272


// Same TF socket as Guition full EmojiPad. R touch shares this SPI bus.
#define SDCARD_CS 10
#define SDCARD_SCK 12
#define SDCARD_MISO 13
#define SDCARD_MOSI 11
#define TOUCH_SPI_CS 38
// Probe at boot, never format. Boards without a usable slot fall back to flash.
#ifndef PCSTATS_ROTATION
#define PCSTATS_ROTATION 0
#endif
static_assert(PCSTATS_ROTATION == 0 || PCSTATS_ROTATION == 2, "Use rotation 0 or 2");
