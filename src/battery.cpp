#include <Arduino.h>
#include <Preferences.h>
#include <algorithm>
#include "soc/soc_caps.h"
#include "driver/gpio.h"
#include "esp_sleep.h"

#define FASTLED_INTERNAL
#include <FastLED.h>

#include "comm.h"
#include "battery.h"
#include "led.h"
#include "_config.h"

/* Interface */
uint32_t battery_voltage        = 0;
float battery_percent           = 0;
uint8_t battery_percent_rounded = 0;
bool low_battery                = false;
bool has_external_power         = false;

/* Open-circuit voltage of a typical 1S LiPo cell */
static const struct {
    uint16_t voltage; // [mV]
    float percent;    // [0-1]
} discharge_curve[] = {
    { 3270, 0.00 },
    { 3610, 0.05 },
    { 3690, 0.10 },
    { 3730, 0.20 },
    { 3770, 0.30 },
    { 3800, 0.40 },
    { 3840, 0.50 },
    { 3870, 0.60 },
    { 3950, 0.70 },
    { 4020, 0.80 },
    { 4110, 0.90 },
    { 4180, 1.00 },
};
static const uint8_t DISCHARGE_CURVE_SIZE = sizeof(discharge_curve) / sizeof(discharge_curve[0]);

static float resistance       = BAT_RESISTANCE_DEFAULT; // [mOhm]
static float measured_voltage = 0;                      // [mV] filtered
static float open_voltage     = 0;                      // [mV] filtered, without the drop caused by the load

typedef struct {
    float voltage; // [mV]
    float current; // [mA]
} battery_sample_t;
static QueueHandle_t sample_queue = NULL;

/* Sums of the samples since the last update */
static float measured_sum    = 0;
static float open_sum        = 0;
static float current_sum     = 0;
static uint16_t sample_count = 0;

/* Sums for the regression of voltage over LED current, its slope is the resistance */
static struct {
    uint16_t count = 0;
    double i = 0, v = 0, ii = 0, iv = 0;
} learn;
static float learn_variation   = 0; // [mA^2] collected over all windows since the last measurement
static float learn_covariation = 0; // [mA*mV]
static bool resistance_known = false;

/* The last measurements, kept across restarts */
static struct {
    uint8_t count                       = 0;
    uint8_t next                        = 0;
    float data[BAT_LEARN_MEASUREMENTS] = { 0 }; // [mOhm]
} measurements;

static uint16_t low_battery_counter = 0;
static uint16_t rise_counter        = 0;

/* The LEDs are pulse-width modulated, so a single reading is not representative */
static float read_voltage() {
    uint32_t sum = 0;
    for (uint8_t i = 0; i < BAT_SAMPLE_READINGS; i++) {
        sum += analogReadMilliVolts(BAT_VOLTAGE_PIN);
    }
    return 2.0f * sum / BAT_SAMPLE_READINGS;
}

/* Charging raises the voltage, so the result is too high then. See charge_offset. */
static float get_open_voltage(float voltage, float current) { return voltage + (current + BAT_BASE_CURRENT) * resistance / 1000.0f; }

/* There is no pin to detect a charger, but connecting one suddenly raises the voltage. This misses a charger that is already connected at startup. */
static bool charging       = false;
static float charge_offset = 0; // [mV] size of that step

static float voltage_to_percent(float voltage) {
    if (voltage <= discharge_curve[0].voltage) { return 0; }

    for (uint8_t i = 1; i < DISCHARGE_CURVE_SIZE; i++) {
        if (voltage < discharge_curve[i].voltage) {
            const auto &low  = discharge_curve[i - 1];
            const auto &high = discharge_curve[i];
            return low.percent + (high.percent - low.percent) * (voltage - low.voltage) / (high.voltage - low.voltage);
        }
    }
    return 1;
}

static void set_percent(float percent) {
    battery_percent         = percent;
    battery_percent_rounded = (uint8_t)(percent * 100);
}

/* Start the filters from a known voltage */
static void reset_estimate(float voltage) {
    measured_voltage   = voltage;
    open_voltage       = get_open_voltage(voltage, led_current);
    battery_voltage    = voltage;
    has_external_power = (voltage > BAT_VOLTAGE_EXTERNAL_POWER);
    rise_counter       = 0;
    set_percent(voltage_to_percent(open_voltage));
}

/* Outliers do not matter, as long as most measurements are good */
static void update_resistance() {
    if (measurements.count < BAT_LEARN_MEASUREMENTS) { return; }

    float sorted[BAT_LEARN_MEASUREMENTS];
    std::copy(measurements.data, measurements.data + BAT_LEARN_MEASUREMENTS, sorted);
    std::sort(sorted, sorted + BAT_LEARN_MEASUREMENTS);
    resistance       = sorted[BAT_LEARN_MEASUREMENTS / 2];
    resistance_known = true;
}

static void load_measurements() {
    Preferences preferences;
    if (!preferences.begin("battery", true)) { return; }
    auto stored = measurements;
    if (preferences.getBytesLength("measurements") == sizeof(stored) &&
        preferences.getBytes("measurements", &stored, sizeof(stored)) == sizeof(stored) &&
        stored.count <= BAT_LEARN_MEASUREMENTS && stored.next < BAT_LEARN_MEASUREMENTS) {
        measurements = stored;
    }
    preferences.end();
    update_resistance();

    for (uint8_t i = 0; i < measurements.count; i++) {
        log_d("Battery: stored measurement %.0f mOhm", measurements.data[i]);
    }
}

static void save_measurements() {
    if (measurements.count == 0) { return; }
    Preferences preferences;
    if (!preferences.begin("battery", false)) { return; }
    preferences.putBytes("measurements", &measurements, sizeof(measurements));
    preferences.end();
}

/* Learn the resistance from the load changes that the animations cause anyway */
static void learn_resistance(float voltage, float current) {
    if (has_external_power || charging || HWCDC::isPlugged()) {
        learn             = {};
        learn_variation   = 0;
        learn_covariation = 0;
        return;
    }

    learn.count++;
    learn.i += current;
    learn.v += voltage;
    learn.ii += current * current;
    learn.iv += current * voltage;
    if (learn.count < BAT_LEARN_SAMPLES) { return; }

    float mean_current = learn.i / learn.count;
    float mean_voltage = learn.v / learn.count;

    /* Deviations are relative to the mean of the window, so slow changes of the cell voltage do not matter */
    learn_variation += learn.ii - learn.i * learn.i / learn.count;
    learn_covariation += learn.iv - learn.i * learn.v / learn.count;
    learn = {};

    if (learn_variation < BAT_LEARN_MIN_VARIATION) { return; }

    /* An error in the current estimate mostly cancels out, as the same estimate is used for the compensation */
    float measured    = -learn_covariation / learn_variation * 1000;
    learn_variation   = 0;
    learn_covariation = 0;
    if (measured < BAT_RESISTANCE_MIN || measured > BAT_RESISTANCE_MAX) { return; }

    measurements.data[measurements.next] = measured;
    measurements.next                    = (measurements.next + 1) % BAT_LEARN_MEASUREMENTS;
    measurements.count                   = min(measurements.count + 1, BAT_LEARN_MEASUREMENTS);

    bool was_known = resistance_known;
    update_resistance();
    if (resistance_known && !was_known) {
        /* The estimate so far is based on the default, so start over */
        open_voltage = get_open_voltage(mean_voltage, mean_current);
        set_percent(voltage_to_percent(open_voltage));
    }

    static uint8_t unsaved = 0;
    unsaved++;
    if (!was_known || unsaved >= BAT_LEARN_SAVE_INTERVAL) {
        save_measurements();
        unsaved = 0;
    }
    log_d("Battery: measured %.0f mOhm, using %.0f mOhm", measured, resistance);
}

void battery_sample() {
    battery_sample_t sample = { .voltage = read_voltage(), .current = (float)led_current };
    xQueueSend(sample_queue, &sample, 0);
}

static void process_samples() {
    battery_sample_t sample;
    while (xQueueReceive(sample_queue, &sample, 0) == pdTRUE) {
        /* Compensate every sample on its own, as the load changes with each animation frame */
        measured_sum += sample.voltage;
        open_sum += get_open_voltage(sample.voltage, sample.current);
        current_sum += sample.current;
        sample_count++;

        learn_resistance(sample.voltage, sample.current);
    }
}

/* Returns the voltage change within the last updates. Updates with a different load are skipped, so that pressing the
   buzzer while connecting the charger does not hide the change. */
static float get_voltage_step(float voltage, float current, bool reset) {
    static float history[BAT_CHARGE_STEP_UPDATES];
    static float history_current = 0;
    static uint8_t count         = 0;
    static uint8_t skipped       = 0;

    if (reset) { count = 0; }
    if (count > 0 && fabsf(current - history_current) > BAT_CHARGE_STEP_MAX_LOAD_CHANGE) {
        skipped++;
        if (skipped <= BAT_CHARGE_STEP_MAX_SKIPPED) { return 0; }
        count = 0;
    }
    skipped         = 0;
    history_current = current;

    if (count == BAT_CHARGE_STEP_UPDATES) {
        std::copy(history + 1, history + BAT_CHARGE_STEP_UPDATES, history);
        count--;
    }
    history[count++] = voltage;
    if (count < BAT_CHARGE_STEP_UPDATES) { return 0; }

    const float *last = &history[BAT_CHARGE_STEP_UPDATES - 3];
    float step        = (last[0] + last[1] + last[2] - history[0] - history[1] - history[2]) / 3;

    /* Wait until the new voltage is stable, otherwise only a part of the step is seen. The charger adds some noise. */
    float spread = *std::max_element(last, last + 3) - *std::min_element(last, last + 3);
    return spread > max(40.0f, fabsf(step) / 6) ? 0 : step;
}

static void update_charging(float voltage, float current) {
    static bool reset = true;
    float step        = get_voltage_step(voltage, current, reset);
    reset             = false;

    if (!charging && step > BAT_CHARGE_STEP) {
        charging      = true;
        charge_offset = step;
        log_d("Battery: charger connected, %+.0f mV", step);
    } else if (charging && (step < -max((float)BAT_CHARGE_STEP, charge_offset / 2) || voltage_to_percent(voltage) < battery_percent)) {
        /* Charging only raises the voltage. So if even the uncorrected voltage is too low for the shown charge, the charger is gone. */
        charging      = false;
        charge_offset = 0;
        log_d("Battery: charger disconnected, %+.0f mV", step);
        set_percent(voltage_to_percent(voltage));
    } else {
        return;
    }
    reset        = true;
    rise_counter = 0;
    open_voltage = voltage;
}

static void update_percent() {
    /* The charge current drops when the cell is almost full, so this is a lower limit while charging */
    float estimate = voltage_to_percent(open_voltage - charge_offset);

    if (has_external_power) {
        set_percent(estimate);
        return;
    }

    if (!charging) {
        if (measured_voltage < BAT_VOLTAGE_CUTOFF) {
            set_percent(0);
        } else if (estimate < battery_percent) {
            set_percent(estimate);
        }
    }

    /* While charging, any lasting rise counts. On battery the cell recovers a bit after heavy load, so only a clear rise does. */
    float threshold = charging ? 0 : BAT_RISE_THRESHOLD;
    if (estimate > battery_percent + threshold || (estimate >= 1 && battery_percent < 1)) {
        rise_counter++;
        if (rise_counter >= BAT_RISE_TIME * 1000 / BAT_UPDATE_INTERVAL) {
            set_percent(estimate);
            rise_counter = 0;
        }
    } else {
        rise_counter = 0;
    }
}

static void update_battery() {
    if (sample_count == 0) { return; }

    float voltage = open_sum / sample_count;
    float current = current_sum / sample_count;
    measured_voltage += (measured_sum / sample_count - measured_voltage) / BAT_VOLTAGE_FILTER_SIZE;
    open_voltage += (voltage - open_voltage) / BAT_OCV_FILTER_SIZE;
    measured_sum = 0;
    open_sum     = 0;
    current_sum  = 0;
    sample_count = 0;

    battery_voltage    = measured_voltage;
    has_external_power = (battery_voltage > BAT_VOLTAGE_EXTERNAL_POWER);

    if (!has_external_power) {
        update_charging(voltage, current);
    }
    update_percent();
}

/* Task implementation */
void battery_setup() {
    sample_queue = xQueueCreate(BAT_SAMPLE_QUEUE_SIZE, sizeof(battery_sample_t));
    pinMode(BAT_VOLTAGE_PIN, INPUT);
    load_measurements();
    reset_estimate(read_voltage());
    log_i("Battery: %.0f mV, %.0f mOhm (%s)", measured_voltage, resistance, resistance_known ? "learned" : "default");
}

void battery_loop() {
    process_samples();

    EVERY_N_MILLIS(BAT_UPDATE_INTERVAL) {
        update_battery();

        /* Check low battery state. Once set, it needs a clear recovery to be reset. */
        if (!charging && battery_percent < (low_battery ? LOW_BATTERY_RECOVERY_THRESHOLD : LOW_BATTERY_THRESHOLD)) {
            low_battery_counter++;

            if (low_battery_counter > 30) {
                low_battery = true;
            }

            if (low_battery_counter > 60) {
                log_e("Low battery, shutting down.");
                shutdown(false);
            }

        } else {
            low_battery_counter = 0;
            low_battery         = false;
        }
    }

    EVERY_N_SECONDS(60) {
        if (!has_external_power) {
            log_d("Battery: %.0f mV measured, %.0f mV open circuit, %d mA LEDs%s (%.1f%%)", measured_voltage, open_voltage, led_current, charging ? ", charging" : "", battery_percent * 100);
        }
    }
}

void shutdown(bool allowWakeupWithBuzzer) {
    save_measurements();

#if SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP
    esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(
        (allowWakeupWithBuzzer ? (1 << BUZZER_BUTTON_PIN) : 0) | (esp_sleep_is_valid_wakeup_gpio((gpio_num_t)BACK_BUTTON_PIN) ? (1 << BACK_BUTTON_PIN) : 0),
        ESP_GPIO_WAKEUP_GPIO_LOW);

    set_state(STATE_SHUTDOWN);
    for (uint8_t i = 0; i < SHUTDOWN_REPORTS; i++) {
        /* Random, because all buzzers might be turned off at the same time */
        uint32_t random_delay = esp_random() % STATE_ANSWER_MAX_DELAY;
        delay(random_delay);
        send_state_update();
        delay(SHUTDOWN_ANIMATION_DURATION / SHUTDOWN_REPORTS - random_delay);
    }
    // FastLED.show() is not thread-safe, so let the LED task draw the dark frame
    FastLED.setBrightness(0);
    delay(50);

    // Disable MOSFET
    digitalWrite(LED_ENABLE_PIN, HIGH);
    gpio_deep_sleep_hold_en();
    if (ESP_OK != gpio_hold_en((gpio_num_t)LED_ENABLE_PIN)) {
        log_e("Could not enable deep sleep hold mode for LED enable pin");
    }
    delay(200);

    while ((allowWakeupWithBuzzer && digitalRead(BUZZER_BUTTON_PIN) == LOW) || digitalRead(BACK_BUTTON_PIN) == LOW) {
        yield();
    }
    delay(50);

    esp_deep_sleep_start();
#else
    esp_restart();
#endif
}