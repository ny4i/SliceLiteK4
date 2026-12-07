// =============================================================================
//  MeteoPlaneRadar
//  ST77916 display driver - pins, QSPI bus, panel init.
//
//  Project: MeteoPlaneRadar - live aircraft radar on a round touchscreen
//  Ported to: Waveshare ESP32-S3-Knob-Touch-LCD-1.8
//             - ESP32-S3-WROOM-1 R8 (8 MB PSRAM)
//             - round 360x360 display, ST77916 controller (QSPI interface)
//             - CST816 capacitive touch (I2C)
//             - no I/O expander on this board (TCA9554 removed)
//
//  Uses the official esp_lcd_st77916 ESP-IDF component (vendored alongside
//  this file, taken from Waveshare's own reference code for a sibling QSPI
//  panel) instead of Arduino_GFX's generic QSPI bus class - the latter
//  produced visible fine banding/tearing on this board that the vetted
//  component does not.
// =============================================================================
#pragma once
#include <Arduino.h>

// --- QSPI pins for the ST77916 panel ---
#define LCD_CS_PIN   14
#define LCD_SCK_PIN  13
#define LCD_D0_PIN   15
#define LCD_D1_PIN   16
#define LCD_D2_PIN   17
#define LCD_D3_PIN   18
#define LCD_RST_PIN  21

// --- Backlight ---
#define LCD_BL_PIN       47
#define BL_PWM_FREQ      20000
#define BL_PWM_RES       10       // 10 bit -> 0..1023
#define BL_MAX           100

// --- Dimensions ---
#define LCD_WIDTH   360
#define LCD_HEIGHT  360

// Initialise the ST77916 (QSPI bus + panel init sequence).
void ST77916_Init();

// Push a full LCD_WIDTH x LCD_HEIGHT canvas to the panel in ONE call - the
// only place a whole-screen buffer is handed to the driver (anti-flicker,
// kept from the original single-flush design).
void LCD_Flush(const uint16_t* fb);

// Backlight, 0-100.
void Backlight_Init();
void Set_Backlight(uint8_t light);
