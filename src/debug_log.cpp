#include "Arduino.h"
#include "_config.h"
#include "comm.h"
#include "custom_usb.h"
#include "freertos/ringbuf.h"
#include <vector>

#ifdef CONFIG_TINYUSB_ENABLED
#include "tusb.h"
#define LOG_PORT usb_cdc
#else
#define LOG_PORT Serial
#endif

volatile bool debug_mode = false;

static bool debug_mode_by_monitor = false;

static RingbufHandle_t log_buffer          = NULL;
static volatile uint32_t overwritten_lines = 0;

/* The website reads this struct as well (util.tsx) */
typedef struct {
    mac_addr_t mac_addr;
    uint32_t age_ms; /* How long ago the packet was received. Until the website reads it, the time when it was received. */
    uint8_t sequence;
    uint32_t time;
    uint8_t text_len;
    char text[];
} __attribute__((packed)) website_log_entry_t;

static volatile bool is_requested_by_website       = false;
static volatile unsigned long time_of_last_request = 0;
static volatile bool is_collector                  = false; /* The website is connected to this device */
static mac_addr_t collector_mac;

static RingbufHandle_t website_buffer = NULL;
static SemaphoreHandle_t website_mutex;
static website_log_entry_t *next_entry = NULL; /* Did not fit into the last chunk */
static size_t next_entry_size;

static bool is_monitor_open() {
#ifdef CONFIG_TINYUSB_ENABLED
    return tud_cdc_connected();
#else
    return (bool)Serial;
#endif
}

int buffered_log_printf(const char *format, ...) {
    if (log_buffer == NULL || xPortInIsrContext()) { return 0; }

    va_list args;
    va_start(args, format);
    int len = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (len < 0 || len + 1 > xRingbufferGetMaxItemSize(log_buffer)) { return 0; }

    char *line = NULL;
    while (xRingbufferSendAcquire(log_buffer, (void **)&line, len + 1, 0) != pdTRUE) {
        /* No space left, so overwrite the oldest line */
        size_t size;
        void *oldest      = xRingbufferReceive(log_buffer, &size, 0);
        overwritten_lines = overwritten_lines + 1;
        if (oldest == NULL) { return 0; }
        vRingbufferReturnItem(log_buffer, oldest);
    }

    va_start(args, format);
    vsnprintf(line, len + 1, format, args);
    va_end(args);
    xRingbufferSendComplete(log_buffer, line);
    return len;
}

static bool is_shown_on_website() {
    unsigned long last_request = time_of_last_request; /* Read it first, otherwise it might be newer than millis() */
    return is_requested_by_website && millis() - last_request < DEBUG_WEBSITE_TIMEOUT;
}

static bool take_website_entry() {
    if (next_entry == NULL) { next_entry = (website_log_entry_t *)xRingbufferReceive(website_buffer, &next_entry_size, 0); }
    return next_entry != NULL;
}

static void return_website_entry() {
    vRingbufferReturnItem(website_buffer, next_entry);
    next_entry = NULL;
}

void request_debug_log(const uint8_t *sender) {
    bool is_new = !is_shown_on_website();
    if (sender != NULL) {
        if (is_collector && !is_new) { return; } /* Another website is connected to the sender */
        memcpy(collector_mac, sender, sizeof(collector_mac));
    } else {
        xSemaphoreTake(website_mutex, portMAX_DELAY);
        if (website_buffer == NULL) { website_buffer = xRingbufferCreate(DEBUG_WEBSITE_BUFFER_SIZE, RINGBUF_TYPE_NOSPLIT); }
        while (is_new && website_buffer != NULL && take_website_entry()) {
            return_website_entry();
        }
        xSemaphoreGive(website_mutex);
    }
    is_collector            = sender == NULL;
    time_of_last_request    = millis();
    is_requested_by_website = true;
    debug_mode              = true;
}

static void add_website_entry(const uint8_t *mac_addr, const debug_log_packet_t *packet, size_t text_len) {
    website_log_entry_t *entry;
    if (website_buffer == NULL || xRingbufferSendAcquire(website_buffer, (void **)&entry, sizeof(website_log_entry_t) + text_len, 0) != pdTRUE) {
        return;
    }
    memcpy(entry->mac_addr, mac_addr, sizeof(entry->mac_addr));
    entry->age_ms   = millis();
    entry->sequence = packet->sequence;
    entry->time     = packet->time;
    entry->text_len = text_len;
    memcpy(entry->text, packet->text, text_len);
    xRingbufferSendComplete(website_buffer, entry);
}

void receive_debug_log(const uint8_t *mac_addr, const uint8_t *data, size_t len) {
    if (!is_collector || !is_shown_on_website() || len <= offsetof(debug_log_packet_t, text) || len > sizeof(debug_log_packet_t)) { return; }
    add_website_entry(mac_addr, (const debug_log_packet_t *)data, len - offsetof(debug_log_packet_t, text));
}

size_t read_debug_log(uint8_t *buffer, size_t size) {
    size_t len = 1;
    buffer[0]  = false;
    if (website_buffer == NULL || !is_shown_on_website()) { return len; }

    xSemaphoreTake(website_mutex, portMAX_DELAY);
    while (take_website_entry()) {
        if (len + next_entry_size > size) {
            buffer[0] = true;
            break;
        }
        next_entry->age_ms = millis() - next_entry->age_ms;
        memcpy(buffer + len, next_entry, next_entry_size);
        len += next_entry_size;
        return_website_entry();
    }
    xSemaphoreGive(website_mutex);
    return len;
}

static String unsent_text;

/* Colors would only take up radio time */
static void add_unsent_text(const String &line) {
    bool is_color_code = false;
    for (char c : line) {
        if (c == '\x1b') { is_color_code = true; }
        if (!is_color_code && c != '\r') { unsent_text += c; }
        if (c == 'm') { is_color_code = false; }
    }
}

/* Sends as many complete lines as fit into a packet */
static bool send_packet_to_website() {
    static uint8_t sequence = 0;

    debug_log_packet_t packet = {
        .type     = ESP_DATA_TYPE_DEBUG_LOG,
        .version  = VERSION_CODE,
        .sequence = sequence,
        .time     = millis(),
    };
    size_t text_len = unsent_text.length();
    if (text_len > sizeof(packet.text)) {
        int end_of_line = unsent_text.lastIndexOf('\n', sizeof(packet.text) - 1);
        text_len        = end_of_line >= 0 ? end_of_line + 1 : sizeof(packet.text);
    }
    memcpy(packet.text, unsent_text.c_str(), text_len);

    if (is_collector) {
        add_website_entry(my_mac_addr, &packet, text_len);
    } else if (esp_now_send(collector_mac, (const uint8_t *)&packet, offsetof(debug_log_packet_t, text) + text_len) != ESP_OK) {
        return false;
    }
    sequence++;
    unsent_text.remove(0, text_len);
    return true;
}

static void send_to_website() {
    static unsigned long last_sent = 0;
    static uint32_t random_delay   = 0; /* Otherwise all buzzers might send at the same time */

    if (is_collector) {
        while (!unsent_text.isEmpty() && send_packet_to_website()) {}
        return;
    }

    unsigned long time     = millis();
    bool is_backlog        = unsent_text.length() > sizeof(debug_log_packet_t::text);
    unsigned long interval = (is_backlog ? DEBUG_LOG_SEND_INTERVAL_BACKLOG : DEBUG_LOG_SEND_INTERVAL) + random_delay;
    /* If many buzzers are lit, there might be no pause */
    bool is_quiet = time - time_of_last_state_update >= DEBUG_LOG_SEND_PAUSE || time - last_sent >= 2 * DEBUG_LOG_SEND_INTERVAL;
    if (unsent_text.isEmpty() || time - last_sent < interval || !is_quiet) { return; }

    send_packet_to_website();
    last_sent    = time;
    random_delay = esp_random() % 50;
}

#if configUSE_TRACE_FACILITY == 1 && configGENERATE_RUN_TIME_STATS == 1
/* Average since the last call, 100 % is one CPU core */
static void log_cpu_load() {
    static std::vector<TaskStatus_t> previous_tasks;
    static configRUN_TIME_COUNTER_TYPE previous_time = 0;
    static unsigned long last_logged                 = 0;

    if (!debug_mode) {
        previous_tasks.clear();
        return;
    }
    if (!previous_tasks.empty() && millis() - last_logged < (is_shown_on_website() ? DEBUG_WEBSITE_CPU_LOAD_INTERVAL : DEBUG_CPU_LOAD_INTERVAL)) { return; }
    last_logged = millis();

    std::vector<TaskStatus_t> tasks(uxTaskGetNumberOfTasks() + 5); /* In case new ones are created in the meantime */
    configRUN_TIME_COUNTER_TYPE time = 0;
    tasks.resize(uxTaskGetSystemState(tasks.data(), tasks.size(), &time));

    String load;
    for (const TaskStatus_t &task : tasks) {
        for (const TaskStatus_t &previous : previous_tasks) {
            if (previous.xTaskNumber != task.xTaskNumber) { continue; }
            uint32_t percentage = (uint64_t)(task.ulRunTimeCounter - previous.ulRunTimeCounter) * 100 / (time - previous_time);
            percentage          = std::min<uint32_t>(percentage, 100); /* The counters are only updated when switching tasks */
            if (percentage > 0) { load += String(load.isEmpty() ? "" : ", ") + task.pcTaskName + " " + percentage + " %"; }
        }
    }
    if (!load.isEmpty()) { log_d("CPU load: %s", load.c_str()); }

    previous_tasks = std::move(tasks);
    previous_time  = time;
}
#else
static void log_cpu_load() {}
#endif

/* The port gives up when nobody reads it for a while, e.g. because the monitor is paused */
static void write_to_port(const String &line) {
    const char *text = line.c_str();
    size_t len       = line.length();
    while (len > 0 && is_monitor_open()) {
        size_t written = LOG_PORT.write((const uint8_t *)text, len);
        text += written;
        len -= written;
        if (len > 0) { vTaskDelay(pdMS_TO_TICKS(10)); }
    }
}

static void log_task(void *param) {
    while (true) {
        bool to_monitor = is_monitor_open();
        bool to_website = is_shown_on_website();
        debug_mode      = debug_mode_by_monitor || to_website;
        if (!to_website) { unsent_text.clear(); }

        if (!to_monitor && !to_website) {
            /* The buffer keeps the latest lines until then */
            log_cpu_load();
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (to_website) {
            send_to_website();
            if (unsent_text.length() > 2 * sizeof(debug_log_packet_t::text)) {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
        }

        size_t size;
        char *item = (char *)xRingbufferReceive(log_buffer, &size, pdMS_TO_TICKS(50));
        if (item != NULL) {
            /* Writing might take long and until it is returned, no new lines fit in */
            String line = item;
            vRingbufferReturnItem(log_buffer, item);

            if (overwritten_lines > 0) {
                line              = String("... ") + overwritten_lines + " lines skipped ...\r\n" + line;
                overwritten_lines = 0;
            }
            if (to_monitor) { write_to_port(line); }
            if (to_website) { add_unsent_text(line); }
        }

        while (LOG_PORT.available() > 0) {
            if (LOG_PORT.read() == 'd') {
                debug_mode_by_monitor = !debug_mode_by_monitor;
                log_i("Debug mode %s.", debug_mode_by_monitor ? "on" : "off");
            }
        }

        log_cpu_load();
    }
}

void debug_log_setup() {
    log_buffer    = xRingbufferCreate(DEBUG_LOG_BUFFER_SIZE, RINGBUF_TYPE_NOSPLIT);
    website_mutex = xSemaphoreCreateMutex();
    xTaskCreate(&log_task, "log_task", 4096, NULL, TASK_PRIO_LOG, NULL);
}
