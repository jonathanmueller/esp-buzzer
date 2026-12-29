#pragma once

/* Included in front of every source file (see platformio.ini). Redirects log_e(), log_w(), log_i() and log_d() to a
 * buffer, so that nobody has to wait for the serial port. */

#ifdef __cplusplus
#include "esp32-hal-log.h"

/* On after sending "d" in the serial monitor (until sent again) or while the website shows the log */
extern volatile bool debug_mode;

void debug_log_setup();

/* The website shows the log of all devices. sender: who collects it for the website, NULL if this device does. */
void request_debug_log(const uint8_t *sender);
void receive_debug_log(const uint8_t *mac_addr, const uint8_t *data, size_t len);

/* What the website has not read yet: 1 byte whether there is more, then any number of website_log_entry_t */
#define DEBUG_LOG_CHUNK_SIZE 512 /* Bluetooth does not allow more */
size_t read_debug_log(uint8_t *buffer, size_t size);

int buffered_log_printf(const char *format, ...);

#define log_printf buffered_log_printf

#undef log_d
#define log_d(format, ...)                                               \
    do {                                                                 \
        if (debug_mode) {                                                \
            log_printf(ARDUHAL_LOG_FORMAT(D, format), ##__VA_ARGS__);    \
        }                                                                \
    } while (0)
#endif
