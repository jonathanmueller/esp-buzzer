#pragma once
#include "_config.h"

#define FASTLED_INTERNAL
#include <FastLED.h>

enum color_t : uint8_t {
    COLOR_RED,
    COLOR_YELLOW,
    COLOR_ORANGE,
    COLOR_GREEN,
    COLOR_TEAL,
    COLOR_BLUE,
    COLOR_MAGENTA,
    COLOR_WHITE,
    COLOR_NUM,
    COLOR_RGB = 255
};

extern color_t buzzer_color;
extern CRGB buzzer_color_rgb;
extern CRGB colors[];
extern CRGB baseColor;

extern CRGB leds[NUM_LEDS];

extern volatile uint16_t led_current; // [mA] estimate for the frame currently shown

void led_setup();

// Shows leds[] and updates led_current
void led_show();
void led_shutdown();

CRGB get_effective_color(color_t color, uint8_t rgb[3]);
const char *get_color_name();