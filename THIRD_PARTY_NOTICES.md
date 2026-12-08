# Third-party notices

These components keep their own licenses:

- SliceOled/Display_ST77916.*, SliceOled/Canvas16.h
  From MeteoPlaneRadar for the Waveshare Knob (Chuck3CZ/WS-Knob-MeteoPlaneRadar),
  MIT License - see SliceOled/LICENSE-MeteoPlaneRadar.txt
- SliceOled/esp_lcd_st77916.c, SliceOled/esp_lcd_st77916.h
  Espressif Systems, Apache License 2.0 (see SPDX headers in the files)
- SliceOled/FreeSans*.h
  GNU FreeFont, converted by Adafruit GFX Library. GPLv3 with the font
  exception (embedding the font in a program does not make the program GPL).

The K4 parser was written for this fork from the published Elecraft K4
Programmer's Reference. The discovery format and sample replies were checked
against the TR4W K4 implementation; no TR4W source was copied. The former
Flex client and VFO sources remain under `reference/` as project history and
are excluded from the Arduino build. No new display library was added.
