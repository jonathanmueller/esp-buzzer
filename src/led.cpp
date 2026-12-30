#include "led.h"
#include "button.h"
#include "battery.h"
#include "nvm.h"
#include "modes/IMode.h"

CRGB leds[NUM_LEDS];
color_t buzzer_color  = COLOR_ORANGE;
CRGB buzzer_color_rgb = CRGB::OrangeRed;

CRGB colors[] = {
    CRGB::Red,
    CRGB::Yellow,
    CRGB::OrangeRed,
    CRGB::Green,
    CRGB::Teal,
    CRGB::Navy,
    CRGB::Purple,
    CRGB::White
};

volatile uint16_t led_current = 0;

// FastLED's power model assumes 5 V. WS2812B draw about the same current at battery voltage.
#define LED_MODEL_VOLTAGE 5
#define LED_MAX_POWER     (LED_MODEL_VOLTAGE * MAX_CURRENT) // [mW]

static volatile bool stop_led_task       = false;
static volatile bool is_led_task_stopped = false;
void led_task(void *param);

void led_show() {
    uint8_t brightness = calculate_max_brightness_for_power_mW(FastLED.getBrightness(), LED_MAX_POWER);
    uint32_t power     = calculate_unscaled_power_mW(leds, NUM_LEDS) * brightness / 256;

    FastLED.show();
    led_current = power / LED_MODEL_VOLTAGE;
}

void led_setup() {
    gpio_deep_sleep_hold_dis();
    gpio_hold_dis((gpio_num_t)LED_ENABLE_PIN);

    pinMode(LED_PIN, OUTPUT);
    gpio_hold_dis((gpio_num_t)LED_PIN);
    pinMode(LED_ENABLE_PIN, OUTPUT);

    // Connect MOSFET to power
    digitalWrite(LED_ENABLE_PIN, LOW);

    FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
    FastLED.setMaxPowerInMilliWatts(LED_MAX_POWER);
    FastLED.setBrightness(255);

    buzzer_color     = nvm_data.color;
    buzzer_color_rgb = CRGB(nvm_data.rgb[0], nvm_data.rgb[1], nvm_data.rgb[2]);
    if (buzzer_color >= COLOR_NUM && buzzer_color != COLOR_RGB) {
        buzzer_color = COLOR_ORANGE;
    }

    fill_solid(leds, NUM_LEDS, 0);

    xTaskCreate(&led_task, "led_loop", 4096, NULL, TASK_PRIO_LED, NULL);
}

/* The data line has to be quiet before the power is cut, otherwise some LEDs light up randomly */
void led_shutdown() {
    stop_led_task = true;
    while (!is_led_task_stopped) { delay(1); }

    digitalWrite(LED_PIN, LOW);
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_ENABLE_PIN, HIGH); // Disable MOSFET

    /* Keep both pins like this in deep sleep */
    ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_hold_en((gpio_num_t)LED_PIN));
    ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_hold_en((gpio_num_t)LED_ENABLE_PIN));
    gpio_deep_sleep_hold_en();
}

void fadeTo(CRGB &rgb, const CRGB &other, uint8_t delta) {
    if (rgb.r != other.r) {
        rgb.r += min(max((int16_t)(other.r - rgb.r), (int16_t)(-(int16_t)delta)), (int16_t)delta);
    }
    if (rgb.g != other.g) {
        rgb.g += min(max((int16_t)(other.g - rgb.g), (int16_t)(-(int16_t)delta)), (int16_t)delta);
    }
    if (rgb.b != other.b) {
        rgb.b += min(max((int16_t)(other.b - rgb.b), (int16_t)(-(int16_t)delta)), (int16_t)delta);
    }
}

static unsigned long time_since_state_change = 0;
static node_state_t last_state               = STATE_DEFAULT;
CRGB baseColor;

CRGB get_effective_color(color_t color, uint8_t rgb[3]) {
    if (color == COLOR_RGB) {
        return CRGB(rgb[0], rgb[1], rgb[2]);
    } else {
        return colors[color];
    }
}

/* The most similar color of the website's color picker */
const char *get_color_name() {
    CRGB color      = get_effective_color(buzzer_color, buzzer_color_rgb.raw);
    uint8_t highest = max(color.r, max(color.g, color.b));
    uint8_t range   = highest - min(color.r, min(color.g, color.b));

    if (range <= highest / 4) { return "Weiß"; }

    int16_t hue; // [degrees]
    if (highest == color.r) {
        hue = 60 * (color.g - color.b) / range;
    } else if (highest == color.g) {
        hue = 120 + 60 * (color.b - color.r) / range;
    } else {
        hue = 240 + 60 * (color.r - color.g) / range;
    }
    if (hue < 0) { hue += 360; }

    if (hue < 10) { return "Rot"; }
    if (hue < 37) { return "Orange"; }
    if (hue < 80) { return "Gelb"; }
    if (hue < 150) { return "Grün"; }
    if (hue < 195) { return "Türkis"; }
    if (hue < 260) { return "Blau"; }
    if (hue < 345) { return "Lila"; }
    return "Rot";
}

void led_task(void *param) {

    unsigned long time;
    while (!stop_led_task) {
        time = millis();

        baseColor = get_effective_color(buzzer_color, buzzer_color_rgb.raw);

        if (current_state != last_state) {
            last_state_change = time;
        }
        last_state              = current_state;
        time_since_state_change = time - last_state_change;

        if (low_battery) {
            fill_solid(leds, NUM_LEDS, (millis() / 100) % 2 == 0 ? CRGB(20, 0, 0) : 0);
        } else {

            switch (current_state) {
                case STATE_DEFAULT:
                    get_current_mode()->display();
                    break;
                case STATE_CONFIG:
                    fill_solid(leds, NUM_LEDS, baseColor.nscale8_video(buzzer_color == COLOR_RGB && digitalRead(BUZZER_BUTTON_PIN) == LOW ? 255 : sin8(millis() / 2) / 6 + 40));
                    break;
                case STATE_SHUTDOWN:
                    {
                        get_current_mode()->display();

                        // The state lasts longer than the animation, so limit this to NUM_LEDS
                        uint8_t leds_to_shutoff = min(1.0f, (float)time_since_state_change / SHUTDOWN_ANIMATION_DURATION) * NUM_LEDS;
                        fill_solid(&leds[(NUM_LEDS - leds_to_shutoff) / 2], leds_to_shutoff, 0);
                    }
                    break;
                case STATE_SHOW_BATTERY:
                    fill_solid(leds, NUM_LEDS, 0);
                    for (uint8_t i = 0; i < NUM_LEDS * battery_percent; i++) {
                        uint8_t rg = i * 255.0f / NUM_LEDS;
                        leds[i]    = CRGB(255 - rg, rg, 0);
                    }

                    if (time_since_state_change > 2000) {
                        set_state(STATE_DEFAULT);
                    }
                    break;
            }
        }

        led_show();
        vTaskDelay(10 / portTICK_PERIOD_MS);

        EVERY_N_MILLIS(BAT_SAMPLE_INTERVAL) {
            FastLED.wait();
            battery_sample();
        }
    }

    fill_solid(leds, NUM_LEDS, 0);
    led_show();
    FastLED.wait();
    is_led_task_stopped = true;
    vTaskDelete(NULL);
}
