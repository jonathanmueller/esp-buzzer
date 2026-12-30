#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <assert.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/timers.h"
#include "nvs_flash.h"
#include "esp_random.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_now.h"
#include "esp_crc.h"
#include "esp32-hal-log.h"
#include "comm.h"
#include <WiFi.h>
#include "battery.h"
#include <map>
#include "button.h"
#include <nvm.h>
#include "modes/ModeDefault.h"

#define FASTLED_INTERNAL
#include <FastLED.h>

#define ESPNOW_QUEUE_SIZE       32
#define IS_BROADCAST_ADDR(addr) ((addr != nullptr) && (memcmp(addr, s_broadcast_mac, ESP_NOW_ETH_ALEN) == 0))

static QueueHandle_t s_comm_queue;
static SemaphoreHandle_t s_my_info_mutex; /* Several tasks send the own state. The last one sent must be the newest. */
static volatile uint32_t dropped_events = 0; /* Logging takes too long for the WiFi task, so the comm task does it */

mac_addr_t s_broadcast_mac = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
mac_addr_t my_mac_addr     = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

uint16_t pingInterval = DEFAULT_PING_INTERVAL;

volatile unsigned long time_of_last_state_update = 0;

peer_data_t peer_data_table[PEER_DATA_TABLE_ENTRIES];

/* What the website does not need to know about a peer, same order as peer_data_table */
typedef struct {
    unsigned long last_sent_ping_us;
    unsigned long last_sent_game_config; /* [ms] */
    uint8_t sent_game_config_count;
} peer_private_data_t;
static peer_private_data_t peer_private_data[PEER_DATA_TABLE_ENTRIES];

static peer_private_data_t *get_private_data(const peer_data_t *peer) {
    return &peer_private_data[peer - peer_data_table];
}

static espnow_data_t s_my_broadcast_info = {
    .type    = ESP_DATA_TYPE_JOIN_ANNOUNCEMENT,
    .version = VERSION_CODE,
    .payload = {
        .node_info = {
            .color               = COLOR_RED,
            .rgb                 = { 255, 0, 0 },
            .current_state       = STATE_DEFAULT,
            .current_mode        = MODE_DEFAULT,
            .current_mode_state  = { .raw = 0 },
            .mode_specific_state = {},
        },
    }
};

unsigned long time_of_last_keep_alive_communication = 0;
unsigned long time_of_last_seen_peer                = 0;

static esp_err_t add_espnow_peer(const uint8_t *mac) {
    esp_now_peer_info_t peer = {};
    peer.channel             = CONFIG_ESPNOW_CHANNEL;
    peer.ifidx               = ESPNOW_WIFI_IF;
    peer.encrypt             = false;
#ifdef CONFIG_ESPNOW_ENCRYPT
    if (!IS_BROADCAST_ADDR(mac)) {
        peer.encrypt = true;
        memcpy(peer.lmk, CONFIG_ESPNOW_LMK, ESP_NOW_KEY_LEN);
    }
#endif
    memcpy(peer.peer_addr, mac, ESP_NOW_ETH_ALEN);

    return esp_now_add_peer(&peer);
}

typedef enum {
    ESPNOW_SEND_CB,
    ESPNOW_RECV_CB,
    ESPNOW_COMMAND,
} espnow_event_id_t;

typedef struct {
    mac_addr_t mac_addr;
    esp_now_send_status_t status;
} espnow_event_send_cb_t;

typedef struct {
    mac_addr_t mac_addr;
    bool is_broadcast;
    uint8_t *data;
    int data_len;
} espnow_event_recv_cb_t;

/* Command from USB or Bluetooth */
typedef struct {
    mac_addr_t mac_addr;
    payload_command_t command;
    uint32_t len;
} espnow_event_command_t;

typedef union {
    espnow_event_send_cb_t send_cb;
    espnow_event_recv_cb_t recv_cb;
    espnow_event_command_t command;
} espnow_event_info_t;

/* When ESPNOW sending or receiving callback function is called, post event to ESPNOW task. */
typedef struct {
    espnow_event_id_t id;
    espnow_event_info_t info;
} espnow_event_t;

/* ESPNOW sending or receiving callback function is called in WiFi task.
 * Users should not do lengthy operations from this task. Instead, post
 * necessary data to a queue and handle it from a lower priority task. */
static void espnow_send_cb(const esp_now_send_info_t *tx_info, esp_now_send_status_t status) {
    const uint8_t *mac_addr = tx_info != NULL ? tx_info->des_addr : NULL;
    espnow_event_t evt;
    espnow_event_send_cb_t *send_cb = &evt.info.send_cb;

    if (mac_addr == NULL) {
        log_e("Send cb arg error");
        return;
    }

    if (status == ESP_NOW_SEND_SUCCESS) { return; }

    evt.id = ESPNOW_SEND_CB;
    memcpy(send_cb->mac_addr, mac_addr, ESP_NOW_ETH_ALEN);
    send_cb->status = status;
    if (xQueueSend(s_comm_queue, &evt, 0) != pdTRUE) {
        dropped_events = dropped_events + 1;
    }
}

static void espnow_recv_cb(const esp_now_recv_info_t *esp_now_info, const uint8_t *data, int len) {
    espnow_event_t evt;
    espnow_event_recv_cb_t *recv_cb = &evt.info.recv_cb;
    const uint8_t *mac_addr         = esp_now_info != NULL ? esp_now_info->src_addr : NULL;

    if (mac_addr == NULL || data == NULL || len <= 0) {
        log_e("Receive cb arg error");
        return;
    }

    evt.id = ESPNOW_RECV_CB;
    memcpy(recv_cb->mac_addr, mac_addr, ESP_NOW_ETH_ALEN);
    recv_cb->is_broadcast = IS_BROADCAST_ADDR(esp_now_info->des_addr);
    /* Zero-pad packets that are too short, e.g. from other firmware versions */
    recv_cb->data = (uint8_t *)calloc(1, max((size_t)len, sizeof(espnow_data_t)));
    if (recv_cb->data == NULL) {
        log_e("Malloc receive data fail");
        return;
    }
    memcpy(recv_cb->data, data, len);
    recv_cb->data_len = len;
    if (xQueueSend(s_comm_queue, &evt, 0) != pdTRUE) {
        dropped_events = dropped_events + 1;
        free(recv_cb->data);
    }
}

bool queue_command(const uint8_t *mac_addr, const payload_command_t *command, uint32_t len) {
    if (s_comm_queue == NULL || len > sizeof(payload_command_t)) { return false; }

    espnow_event_t evt = { .id = ESPNOW_COMMAND };
    memcpy(evt.info.command.mac_addr, mac_addr, ESP_NOW_ETH_ALEN);
    memcpy(&evt.info.command.command, command, len);
    evt.info.command.len = len;

    if (xQueueSend(s_comm_queue, &evt, 0) != pdTRUE) {
        dropped_events = dropped_events + 1;
        return false;
    }
    return true;
}

void reset_shutdown_timer() {
    unsigned long time                    = millis();
    time_of_last_keep_alive_communication = time;
    time_of_last_seen_peer                = time;
}

void update_my_info() {
    xSemaphoreTakeRecursive(s_my_info_mutex, portMAX_DELAY);
    unsigned long time = millis();

    s_my_broadcast_info.payload.node_info = {
        .node_type          = has_external_power ? NODE_TYPE_CONTROLLER : NODE_TYPE_BUZZER,
        .battery_percent    = battery_percent_rounded,
        .battery_voltage    = (uint16_t)battery_voltage,
        .color              = buzzer_color,
        .rgb                = { buzzer_color_rgb.r, buzzer_color_rgb.g, buzzer_color_rgb.b },
        .key_config         = nvm_data.key_config,
        .current_state      = current_state,
        .current_mode       = nvm_data.mode,
        .current_mode_state = get_current_mode()->getState(),
        .game_config_crc    = nvm_data.game_config.crc,
    };

    get_current_mode()->update_mode_specific_state(&s_my_broadcast_info.payload.node_info.mode_specific_state);
    /* If we're not a controller, the first peer is ourself */
    if (!has_external_power) {
        peer_data_table[0].last_seen = time;
        peer_data_table[0].node_info = s_my_broadcast_info.payload.node_info;
    }
    xSemaphoreGiveRecursive(s_my_info_mutex);
}

static volatile bool is_state_update_scheduled          = false;
static volatile unsigned long state_update_scheduled_at = 0;
static volatile uint32_t state_update_delay             = 0;

void send_state_update() {
    is_state_update_scheduled = false;
    xSemaphoreTakeRecursive(s_my_info_mutex, portMAX_DELAY);
    update_my_info();
    esp_err_t ret = esp_now_send(s_broadcast_mac, (const uint8_t *)&s_my_broadcast_info, sizeof(s_my_broadcast_info));
    xSemaphoreGiveRecursive(s_my_info_mutex);
    time_of_last_state_update = millis();

    if (ret == ESP_OK) {
        log_v("Broadcasting node information.");
    } else {
        log_e("Send error: %s", esp_err_to_name(ret));
    }
}

/* Sends the last state update again. Unlike a broadcast, the radio repeats it until it is acknowledged. */
void send_last_state_to_controllers() {
    xSemaphoreTakeRecursive(s_my_info_mutex, portMAX_DELAY);
    for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
        if (!is_controller(&peer_data_table[i])) { continue; }

        esp_err_t ret = esp_now_send(peer_data_table[i].mac_addr, (const uint8_t *)&s_my_broadcast_info, sizeof(s_my_broadcast_info));
        if (ret != ESP_OK) {
            log_e("Send error: %s", esp_err_to_name(ret));
        }
    }
    xSemaphoreGiveRecursive(s_my_info_mutex);
}

void schedule_state_update() {
    if (is_state_update_scheduled) { return; }
    state_update_scheduled_at = millis();
    state_update_delay        = esp_random() % STATE_ANSWER_MAX_DELAY;
    is_state_update_scheduled = true;
}

void send_scheduled_state_update() {
    if (is_state_update_scheduled && millis() - state_update_scheduled_at >= state_update_delay) { send_state_update(); }
}

esp_err_t get_peer_info(const uint8_t *mac_addr, peer_data_t **data) {
    if (mac_addr == NULL || data == NULL) {
        return ESP_ERR_ESPNOW_ARG;
    }

    for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
        if (memcmp(peer_data_table[i].mac_addr, mac_addr, ESP_NOW_ETH_ALEN) == 0) {
            *data = &peer_data_table[i];
            return ESP_OK;
        }
    }

    return ESP_ERR_ESPNOW_NOT_FOUND;
}

static esp_err_t get_or_create_peer_info(const uint8_t *mac_addr, peer_data_t **data) {
    if (mac_addr == NULL || data == NULL) {
        return ESP_ERR_ESPNOW_ARG;
    }

    for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
        if (memcmp(peer_data_table[i].mac_addr, mac_addr, ESP_NOW_ETH_ALEN) == 0) {
            *data = &peer_data_table[i];
            return ESP_OK;
        }
    }

    for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
        if (IS_BROADCAST_ADDR(peer_data_table[i].mac_addr)) {
            memset(&peer_data_table[i], 0, sizeof(peer_data_t));
            memset(&peer_private_data[i], 0, sizeof(peer_private_data_t));
            memcpy(&peer_data_table[i].mac_addr, mac_addr, ESP_NOW_ETH_ALEN);

            *data = &(peer_data_table[i]);
            return ESP_OK;
        }
    }

    return ESP_ERR_ESPNOW_FULL;
}

static esp_err_t remove_peer_info(const uint8_t *mac_addr) {
    if (mac_addr == NULL) {
        return ESP_ERR_ESPNOW_ARG;
    }
    for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
        if (memcmp(peer_data_table[i].mac_addr, mac_addr, ESP_NOW_ETH_ALEN) == 0) {
            memset(peer_data_table[i].mac_addr, 0xFF, ESP_NOW_ETH_ALEN);
            return ESP_OK;
        }
    }

    return ESP_ERR_ESPNOW_NOT_FOUND;
}

static void remove_peer(const uint8_t *mac_addr) {
    esp_err_t ret = esp_now_del_peer(mac_addr);
    if (ret != ESP_OK) {
        log_e("Could not remove " MACSTR ": %s", MAC2STR(mac_addr), esp_err_to_name(ret));
    }
    remove_peer_info(mac_addr);
}

/* Finds a peer that has just sent something, or adds it. Returns NULL if that is not possible. */
static peer_data_t *update_peer(const uint8_t *mac_addr, uint8_t version) {
    peer_data_t *peer_data;
    if (get_or_create_peer_info(mac_addr, &peer_data) != ESP_OK) {
        log_w("Peer list is full. Ignoring " MACSTR ".", MAC2STR(mac_addr));
        return NULL;
    }

    if (!esp_now_is_peer_exist(mac_addr)) {
        log_v("Adding peer to list (" MACSTR ").", MAC2STR(mac_addr));
        esp_err_t ret = add_espnow_peer(mac_addr);
        if (ret != ESP_OK) {
            log_e("Could not add " MACSTR ": %s", MAC2STR(mac_addr), esp_err_to_name(ret));
            remove_peer_info(mac_addr);
            return NULL;
        }
    }

    peer_data->last_seen = millis();
    peer_data->version   = version;
    return peer_data;
}

void send_ping(const uint8_t *mac_addr) {
    espnow_data_t ping = {
        .type    = ESP_DATA_TYPE_PING_PONG,
        .version = VERSION_CODE,
        .payload = {
            .ping_pong = {
                .stage      = PING_PONG_STAGE_PING,
                .latency_us = 0,
                .rssi       = 0,
            },
        },
    };

    peer_data_t *peer_data;
    if (get_peer_info(mac_addr, &peer_data) != ESP_OK) { return; }
    get_private_data(peer_data)->last_sent_ping_us = micros();

    esp_err_t ret = esp_now_send(mac_addr, (const uint8_t *)&ping, sizeof(ping));
    if (ret == ESP_OK) {
        log_v("Pinging %2x:%2x:%2x:%2x:%2x:%2x", mac_addr[0], mac_addr[1], mac_addr[2], mac_addr[3], mac_addr[4], mac_addr[5]);
    } else {
        log_e("Send error: %s", esp_err_to_name(ret));
    }
}

static void cleanup_peer_list() {
    unsigned long time = millis();
    {
        bool head = true;

        esp_now_peer_info_t peer;
        peer_data_t *peer_data;
        while (esp_now_fetch_peer(head, &peer) == ESP_OK) {
            head = false;

            if (get_peer_info(peer.peer_addr, &peer_data) == ESP_OK) {
                unsigned long timeSinceLastSeen = time - peer_data->last_seen;
                if (timeSinceLastSeen > SECONDS_TO_REMEMBER_PEERS * 1000) {
                    log_d("Removing peer " MACSTR ", last seen %.1fs ago.", MAC2STR(peer.peer_addr), timeSinceLastSeen / 1000.0f);
                    remove_peer(peer.peer_addr);
                } else {
                    // log_d("Peer: " MACSTR " last seen %.1fs ago, keeping.", MAC2STR(peer.peer_addr), timeSinceLastSeen / 1000.0f);
                }
            }
        }
    }

    for (uint8_t i = 0; i < node_mode_t::NUM_MODES; i++) {
        IMode *mode = get_mode((node_mode_t)i);
        for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
            /* Give each mode a chance to clean up peer state */
            mode->cleanup_peer_data(&peer_data_table[i]);
        }
    }
}

/* The website addresses the device it is connected to with a MAC address of all zeros */
static bool is_my_address(const uint8_t *mac_addr) {
    static const mac_addr_t zero_mac = { 0 };
    return memcmp(mac_addr, zero_mac, ESP_NOW_ETH_ALEN) == 0 || memcmp(mac_addr, my_mac_addr, ESP_NOW_ETH_ALEN) == 0;
}

static void allow_sending_game_config() {
    for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
        peer_private_data[i].sent_game_config_count = 0;
    }
}

/* The game config of the controller applies to all buzzers, also to those that were turned off or missed the change */
static void send_game_config_if_different(peer_data_t *peer) {
    if (!has_external_power || peer->node_info.node_type != NODE_TYPE_BUZZER ||
        peer->node_info.game_config_crc == nvm_data.game_config.crc) {
        return;
    }

    peer_private_data_t *private_data = get_private_data(peer);
    if (private_data->sent_game_config_count >= GAME_CONFIG_MAX_SENDS ||
        (private_data->sent_game_config_count > 0 && millis() - private_data->last_sent_game_config < GAME_CONFIG_RESEND_INTERVAL)) {
        return;
    }
    private_data->sent_game_config_count++;
    private_data->last_sent_game_config = millis();

    log_d("Sending game config to " MACSTR ".", MAC2STR(peer->mac_addr));
    payload_command_t command = { .command = COMMAND_SET_GAME_CONFIG };
    command.args.game_config  = nvm_data.game_config;
    executeCommand(peer->mac_addr, &command, sizeof(command));
}

static void answer_with_state(bool is_broadcast) {
    if (is_broadcast) {
        schedule_state_update();
    } else {
        send_state_update();
    }
}

boolean executeCommand(uint8_t mac_addr[6], payload_command_t *command, uint32_t len, const uint8_t *sender, bool received_as_broadcast) {
    bool is_broadcast = received_as_broadcast || IS_BROADCAST_ADDR(mac_addr);

    if (mac_addr != NULL && !is_my_address(mac_addr)) {
        /* Don't execute here, but on peer node */
        log_v("Received a command for another peer.");

        espnow_data_t relayed_command = {};
        relayed_command.type          = ESP_DATA_TYPE_COMMAND;
        relayed_command.version       = VERSION_CODE;

        if (len > sizeof(relayed_command.payload.command)) {
            log_e("Command too long (%" PRIu32 " bytes)", len);
            return false;
        }
        memcpy(&relayed_command.payload.command, command, len);

        esp_err_t ret = esp_now_send(mac_addr, (uint8_t *)&relayed_command, sizeof(relayed_command));
        if (ret == ESP_OK) {
            log_v("Relaying command...");
        } else {
            log_e("Send error: %s", esp_err_to_name(ret));
        }

        if (!IS_BROADCAST_ADDR(mac_addr)) {
            return true;
        }
    }

    log_v("Received a command for me.");

    /* Execute command */
    switch (command->command) {
        case COMMAND_SET_COLOR:
            {
                color_t color = command->args.set_color.color;
                if (color == COLOR_RGB) {
                    nvm_data.color = color;
                    memcpy(nvm_data.rgb, command->args.set_color.rgb, 3);

                    buzzer_color     = nvm_data.color;
                    buzzer_color_rgb = CRGB(nvm_data.rgb[0], nvm_data.rgb[1], nvm_data.rgb[2]);

                    nvm_save();
                    answer_with_state(is_broadcast);
                    return true;
                } else if (color < COLOR_NUM) {
                    nvm_data.color = color;
                    buzzer_color   = nvm_data.color;
                    nvm_save();
                    answer_with_state(is_broadcast);
                    return true;
                }
                return false;
            }
            break;
        case COMMAND_SET_GAME_CONFIG:
            {
                game_config_t *game_config = &command->args.game_config;
                uint16_t crc               = esp_rom_crc16_be(0, (const uint8_t *)game_config, (const uint8_t *)&game_config->crc - (const uint8_t *)game_config);
                if (crc != game_config->crc) {
                    log_e("Received invalid game config (%lu), (CRC mismatch %2x vs %2x). Ignoring", (const uint8_t *)&game_config->crc - (const uint8_t *)game_config, crc, game_config->crc);
                    return false;
                } else {
                    log_d("Received game config update.");
                    if (memcmp(&nvm_data.game_config, game_config, sizeof(game_config_t)) != 0) {
                        nvm_data.game_config = *game_config;
                        nvm_save();
                        allow_sending_game_config();
                    }
                    answer_with_state(is_broadcast);
                    return true;
                }
            }
            break;
        case COMMAND_SET_KEY_CONFIG:
            {
                key_config_t *key_config = &command->args.key_config;
                log_d("Received key config update.");
                nvm_data.key_config = *key_config;
                nvm_save();
                answer_with_state(is_broadcast);
                return true;
            }
            break;
        case COMMAND_SET_MODE:
            {
                node_mode_t mode = command->args.mode;
                if (has_external_power) {
                    /* The controller is not a player */
                    log_d("Ignoring mode command.");
                } else if (mode < node_mode_t::NUM_MODES) {
                    set_mode(mode);
                } else {
                    log_e("Received invalid mode %d", mode);
                }
                return true;
            }
            break;
        case COMMAND_FORCE_BUZZ:
            modeDefault->buzz(true);
            return true;
        case COMMAND_REJECT_BUZZ:
            modeDefault->rejectBuzz(command->args.reject_buzz.remaining_ms);
            return true;
        case COMMAND_SET_INACTIVE:
            if (is_broadcast) { modeDefault->forgetBuzzes(); }
            modeDefault->setActive(false);
            answer_with_state(is_broadcast);
            return true;
        case COMMAND_SET_ACTIVE:
            if (is_broadcast) {
                modeDefault->forgetBuzzes();
            } else {
                modeDefault->ignoreCurrentBuzzes();
            }
            modeDefault->setActive(true);
            answer_with_state(is_broadcast);
            return true;
        case COMMAND_RESET:
            log_d("Received restart command.");
            esp_restart();
            return true;
        case COMMAND_SHUTDOWN:
            if (has_external_power) {
                /* The controller has no button to turn it on again */
                log_d("Ignoring shutdown command.");
                return true;
            }
            log_d("Received shutdown command.");
            shutdown(true);
            return true;
        case COMMAND_SHOW_DEBUG_LOG:
            request_debug_log(sender);
            return true;
        default:
            log_d("Unknown command received (id=%d)", command->command);
            break;
    }
    return false;
}

static void comm_maintenance() {
    unsigned long time = millis();

    EVERY_N_SECONDS(1) { cleanup_peer_list(); }

    EVERY_N_MILLIS(ANNOUNCEMENT_INTERVAL) { schedule_state_update(); }
    send_scheduled_state_update(); /* loop() is blocked in config mode */

    if (!has_external_power) {
        /* Check for ">" in both of these time delta checks, otherwise an integer underflow will occur */
        if ((time > time_of_last_keep_alive_communication) && (time - time_of_last_keep_alive_communication > (SHUTDOWN_TIME_NO_BUZZING_SECONDS * 1000))) {
            log_i("Nobody pushing any buttons. Shutting down...");
            FastLED.setBrightness(10);
            shutdown(true);
        } else if ((time > time_of_last_seen_peer) && (time - time_of_last_seen_peer > (SHUTDOWN_TIME_NO_COMMS_SECONDS * 1000))) {
            log_i("No other buzzer near me. Shutting down...");
            FastLED.setBrightness(10);
            shutdown(true);
        }
    }

    EVERY_N_MILLIS_I(peerPing, pingInterval) {
        if (pingInterval != 0) {
            static uint8_t peerToPing = 0;
            bool head                 = true;
            esp_now_peer_info_t peer;
            peer_data_t *peer_data;
            uint8_t i = 0;
            while (esp_now_fetch_peer(head, &peer) == ESP_OK) {
                head = false;
                if (i++ < peerToPing) {
                    continue;
                }

                if (get_peer_info(peer.peer_addr, &peer_data) == ESP_OK && is_compatible(peer_data)) {
                    send_ping(peer.peer_addr);
                    break;
                }
            }
            peerToPing++;
            if (esp_now_fetch_peer(head, &peer) != ESP_OK) {
                peerToPing = 0;
            }
        }
    }
    peerPing.setPeriod(pingInterval);
}

static void comm_task(void *pvParameter) {
    espnow_event_t evt;
    BaseType_t newQueueEntry;

    log_i("Connecting to the node network...");

    s_my_broadcast_info.type = ESP_DATA_TYPE_JOIN_ANNOUNCEMENT;
    send_state_update();
    s_my_broadcast_info.type = ESP_DATA_TYPE_STATE_UPDATE;

    while (true) {
        newQueueEntry      = xQueueReceive(s_comm_queue, &evt, 500 / portTICK_PERIOD_MS);
        unsigned long time = millis();

        static uint32_t logged_dropped_events = 0;
        if (dropped_events != logged_dropped_events) {
            logged_dropped_events = dropped_events;
            log_w("Queue full, dropped %" PRIu32 " events.", logged_dropped_events);
        }

        if (newQueueEntry == pdTRUE) {
            switch (evt.id) {
                case ESPNOW_SEND_CB:
                    {
                        espnow_event_send_cb_t *send_cb = &evt.info.send_cb;
                        log_e("Data send to " MACSTR " failed.", MAC2STR(send_cb->mac_addr));
                        break;
                    }
                case ESPNOW_RECV_CB:
                    {
                        espnow_event_recv_cb_t *recv_cb = &evt.info.recv_cb;
                        espnow_data_t *data             = (espnow_data_t *)recv_cb->data;

                        if (data->version != VERSION_CODE) {
                            log_d("Received data with different version (%d)", data->version);
                            if (data->type == ESP_DATA_TYPE_JOIN_ANNOUNCEMENT || data->type == ESP_DATA_TYPE_STATE_UPDATE) {
                                /* The website shows which buzzers have the wrong firmware */
                                time_of_last_seen_peer = time;
                                peer_data_t *peer_data = update_peer(recv_cb->mac_addr, data->version);
                                if (peer_data != NULL) { peer_data->node_info = {}; }
                            }
                            free(recv_cb->data);
                            break;
                        }

                        switch (data->type) {
                            case ESP_DATA_TYPE_JOIN_ANNOUNCEMENT:
                                /* Give them my info */
                                schedule_state_update();

                                time_of_last_keep_alive_communication = time; // This is a notable event -> reset shutdown timer

                                /* Intentional fallthrough */
                            case ESP_DATA_TYPE_STATE_UPDATE:
                                {
                                    time_of_last_seen_peer    = time;
                                    time_of_last_state_update = time;

                                    payload_node_info_t *node_info = &data->payload.node_info;

                                    log_v("Received node state from " MACSTR ": type=%d, color=%d, mode=%d, ss_crc=%04x, battery=%dmV (%d%%)", MAC2STR(recv_cb->mac_addr), node_info->node_type, node_info->color, node_info->current_mode, node_info->mode_specific_state.mode_simon_says.game_crc, node_info->battery_voltage, node_info->battery_percent);

                                    if (node_info->current_state == STATE_SHUTDOWN) {
                                        if (esp_now_is_peer_exist(recv_cb->mac_addr)) {
                                            log_d(MACSTR " is turning off.", MAC2STR(recv_cb->mac_addr));
                                            remove_peer(recv_cb->mac_addr);
                                        }
                                        break;
                                    }

                                    boolean notSeenBefore  = !esp_now_is_peer_exist(recv_cb->mac_addr);
                                    peer_data_t *peer_data = update_peer(recv_cb->mac_addr, data->version);
                                    if (peer_data == NULL) { break; }

                                    get_current_mode()->onReceiveState(peer_data, node_info);
                                    memcpy(&peer_data->node_info, node_info, sizeof(payload_node_info_t));
                                    send_game_config_if_different(peer_data);

                                    if (notSeenBefore) {
                                        /* Ping when we first see them */
                                        send_ping(recv_cb->mac_addr);
                                    }

                                    if (node_info->node_type == NODE_TYPE_CONTROLLER) {
                                        time_of_last_keep_alive_communication = time; // When a controller is present -> prevent sleeping
                                    }
                                }
                                break;

                            case ESP_DATA_TYPE_PING_PONG:
                                {
                                    if (esp_now_is_peer_exist(recv_cb->mac_addr) == false) {
                                        log_v("Ignoring ping from unknown peer %2x:%2x:%2x:%2x:%2x:%2x", recv_cb->mac_addr[0], recv_cb->mac_addr[1], recv_cb->mac_addr[2], recv_cb->mac_addr[3], recv_cb->mac_addr[4], recv_cb->mac_addr[5]);
                                        break;
                                    }

                                    ping_pong_stage_t stage = data->payload.ping_pong.stage;
                                    peer_data_t *peer_data;
                                    if (get_peer_info(recv_cb->mac_addr, &peer_data) == ESP_OK && is_compatible(peer_data)) {
                                        unsigned long time_us            = micros();
                                        unsigned long *last_sent_ping_us = &get_private_data(peer_data)->last_sent_ping_us;
                                        if (stage > PING_PONG_STAGE_PING) {
                                            peer_data->latency_us = min(65535UL, time_us - *last_sent_ping_us);
                                        }
                                        if (stage < PING_PONG_STAGE_DATA2) {
                                            espnow_data_t pong = {
                                                .type    = ESP_DATA_TYPE_PING_PONG,
                                                .version = VERSION_CODE,
                                                .payload = {
                                                    .ping_pong = {
                                                        .stage      = (ping_pong_stage_t)(stage + 1),
                                                        .latency_us = peer_data->latency_us,
                                                        .rssi       = peer_data->rssi,
                                                    },
                                                },
                                            };

                                            esp_err_t ret = esp_now_send(recv_cb->mac_addr, (const uint8_t *)&pong, sizeof(pong));
                                            if (ret != ESP_OK) {
                                                log_e("Send error: %s", esp_err_to_name(ret));
                                            }
                                        }

                                        // log_d("%s (stage=%d, latency=%dus, rssi=%ddBm)", (stage % 2) == 0 ? "Ping" : "Pong", stage, data->payload.ping_pong.latency_us, data->payload.ping_pong.rssi);
                                        *last_sent_ping_us = time_us;

                                        if (stage > PING_PONG_STAGE_PONG) {
                                            log_v("Connection info: %2x:%2x:%2x:%2x:%2x:%2x: latency: %dus, rssi=%d", recv_cb->mac_addr[0], recv_cb->mac_addr[1], recv_cb->mac_addr[2], recv_cb->mac_addr[3], recv_cb->mac_addr[4], recv_cb->mac_addr[5], peer_data->latency_us, peer_data->rssi);
                                        }
                                    }
                                }
                                break;
                            case ESP_DATA_TYPE_COMMAND:
                                executeCommand(NULL, &data->payload.command, sizeof(payload_command_t), recv_cb->mac_addr, recv_cb->is_broadcast);
                                break;
                            case ESP_DATA_TYPE_DEBUG_LOG:
                                receive_debug_log(recv_cb->mac_addr, recv_cb->data, recv_cb->data_len);
                                break;
                            default:
                                log_e("Unknown data packet received (type=%d)", data->type);
                                break;
                        }

                        free(recv_cb->data);
                        break;
                    }
                case ESPNOW_COMMAND:
                    executeCommand(evt.info.command.mac_addr, &evt.info.command.command, evt.info.command.len);
                    break;
                default:
                    log_e("Callback type error: %d", evt.id);
                    break;
            }
        }

        comm_maintenance();
    }

    vTaskDelete(NULL);
}

static esp_err_t espnow_init(void) {
    esp_base_mac_addr_get(my_mac_addr);

    s_my_info_mutex = xSemaphoreCreateRecursiveMutex();
    s_comm_queue    = xQueueCreate(ESPNOW_QUEUE_SIZE, sizeof(espnow_event_t));
    if (s_my_info_mutex == NULL || s_comm_queue == NULL) {
        log_e("Create mutex fail");
        return ESP_FAIL;
    }

    /* init peer data */
    for (uint8_t i = 0; i < PEER_DATA_TABLE_ENTRIES; i++) {
        memset(peer_data_table[i].mac_addr, 0xFF, ESP_NOW_ETH_ALEN);
    }

    if (!has_external_power) {
        /* If we're not a controller, the first peer is ourself */
        memcpy(peer_data_table[0].mac_addr, my_mac_addr, ESP_NOW_ETH_ALEN);
        peer_data_table[0].latency_us = 0;
        peer_data_table[0].rssi       = 0;
        peer_data_table[0].version    = VERSION_CODE;
        update_my_info();
    }

    /* Initialize ESPNOW and register sending and receiving callback function. */
    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_send_cb(espnow_send_cb));
    ESP_ERROR_CHECK(esp_now_register_recv_cb(espnow_recv_cb));

#if CONFIG_ESPNOW_ENABLE_POWER_SAVE
    ESP_ERROR_CHECK(esp_now_set_wake_window(CONFIG_ESPNOW_WAKE_WINDOW));
    ESP_ERROR_CHECK(esp_wifi_connectionless_module_set_wake_interval(CONFIG_ESPNOW_WAKE_INTERVAL));
#endif
    /* Set primary master key. */
    ESP_ERROR_CHECK(esp_now_set_pmk((uint8_t *)CONFIG_ESPNOW_PMK));

    /* Add broadcast peer information to peer list. */
    ESP_ERROR_CHECK(add_espnow_peer(s_broadcast_mac));

    xTaskCreate(&comm_task, "comm_task", 4096, NULL, TASK_PRIO_COMM, NULL);

    return ESP_OK;
}

typedef struct
{
    unsigned frame_ctrl  : 16;   // 2 bytes / 16 bit fields
    unsigned duration_id : 16;   // 2 bytes / 16 bit fields
    uint8_t addr1[6];            // receiver address
    uint8_t addr2[6];            // sender address
    uint8_t addr3[6];            // filtering address
    unsigned sequence_ctrl : 16; // 2 bytes / 16 bit fields
} wifi_ieee80211_mac_hdr_t;      // 24 bytes

typedef struct
{
    wifi_ieee80211_mac_hdr_t hdr;
    unsigned category_code : 8; // 1 byte / 8 bit fields
    uint8_t oui[3];             // 3 bytes / 24 bit fields
    uint8_t payload[0];
} wifi_ieee80211_packet_t;

void promiscuous_rx_cb(void *buf, wifi_promiscuous_pkt_type_t type) {
    if (type != WIFI_PKT_MGMT) {
        /* Should never happen because we are filtering */
        return;
    }

    static const uint8_t ACTION_SUBTYPE  = 0xd0;
    static const uint8_t ESPRESSIF_OUI[] = { 0x18, 0xfe, 0x34 };
    static peer_data_t *peer_data;

    const wifi_promiscuous_pkt_t *ppkt  = (wifi_promiscuous_pkt_t *)buf;
    const wifi_ieee80211_packet_t *ipkt = (wifi_ieee80211_packet_t *)ppkt->payload;
    const wifi_ieee80211_mac_hdr_t *hdr = &ipkt->hdr;

    // Only continue processing if this is an action frame containing the Espressif OUI.
    if ((ACTION_SUBTYPE == (hdr->frame_ctrl & 0xFF)) && memcmp(ipkt->oui, ESPRESSIF_OUI, 3) == 0) {
        if (get_peer_info(hdr->addr2, &peer_data) == ESP_OK) {
            peer_data->rssi = ppkt->rx_ctrl.rssi;
            log_v("Packet from %2x:%2x:%2x:%2x:%2x:%2x: RSSI = %ddBm", hdr->addr2[0], hdr->addr2[1], hdr->addr2[2], hdr->addr2[3], hdr->addr2[4], hdr->addr2[5], ppkt->rx_ctrl.rssi);
        }
    }
}

/* WiFi should start before using ESPNOW */
void comm_setup(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    ESP_ERROR_CHECK(esp_wifi_set_mode(ESPNOW_WIFI_MODE));

    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_ERROR_CHECK(esp_wifi_set_channel(CONFIG_ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE));

    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));

    wifi_promiscuous_filter_t filter = { .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT };
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_filter(&filter));

    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_rx_cb(&promiscuous_rx_cb));

#if CONFIG_ESPNOW_ENABLE_LONG_RANGE
    ESP_ERROR_CHECK(esp_wifi_set_protocol(ESPNOW_WIFI_IF, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_LR));
#endif

    espnow_init();
}