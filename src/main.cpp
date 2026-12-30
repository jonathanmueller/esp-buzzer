#include <Arduino.h>
#include <Preferences.h>
#include "battery.h"
#include "button.h"
#include "led.h"
#include "comm.h"
#include "custom_usb.h"
#include "nvm.h"
#include "bluetooth.h"
#include "_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_task_wdt.h"
#include "modes/IMode.h"

static RTC_NOINIT_ATTR uint8_t boot_attempts = 0;
void check_safe_mode() {
    boot_attempts++;

    esp_reset_reason_t reason = esp_reset_reason();

    if (reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT || reason == ESP_RST_WDT) {
        log_i("Reboot reason = %d", reason);
        if (boot_attempts > 5) {
            log_e("Possible reboot loop. Delaying execution...");
            delay(boot_attempts * 1000);
        } else if (reason == ESP_RST_TASK_WDT) {
            /* We might be immediately after flash -> reboot to clear the reason */
            esp_restart();
        }
    } else {
        /* Reset boot attempts */
        boot_attempts = 0;
    }
}

/* Unexpected restarts mostly happen on battery, where nobody reads the log. So count them permanently. */
static void log_restarts() {
    static const struct {
        esp_reset_reason_t reason;
        const char *name;
    } reasons[] = {
        { ESP_RST_POWERON, "power_on" }, // Battery connected or voltage collapsed completely
        { ESP_RST_BROWNOUT, "brownout" },
        { ESP_RST_PANIC, "panic" },
        { ESP_RST_INT_WDT, "int_wdt" },
        { ESP_RST_TASK_WDT, "task_wdt" },
        { ESP_RST_WDT, "wdt" },
    };

    Preferences preferences;
    if (!preferences.begin("restarts", false)) { return; }
    for (const auto &entry : reasons) {
        uint32_t count = preferences.getUInt(entry.name, 0);
        if (esp_reset_reason() == entry.reason) {
            count++;
            preferences.putUInt(entry.name, count);
        }
        if (count > 0) {
            log_i("Restarts by %s: %" PRIu32, entry.name, count);
        }
    }
    preferences.end();
}

void setup(void) {
    debug_log_setup();
    Serial.begin(115200);
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
    // Send errors of the core to the USB port
    Serial.setDebugOutput(true);
#endif

    usb_setup();

    check_safe_mode();
    log_i("Starting application...");

    nvm_setup();
    log_restarts();
    battery_setup();
    mode_validate();
    button_setup();
    led_setup();
    comm_setup();

    mode_setup();

    bluetooth_init();
}

void loop() {
    battery_loop();
    button_loop();
    bluetooth_loop();
    get_current_mode()->loop();
    send_scheduled_state_update();

    if (boot_attempts > 0 && millis() > 30000) {
        log_d("Boot seems successful.");
        boot_attempts = 0;
    }

    delay(1); /* Otherwise the CPU never rests */
}
