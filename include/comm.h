
#pragma once

#include "button.h"
#include "mode.h"
#include "esp_now.h"
#include "led.h"
#include "_config.h"

#undef CONFIG_ESPNOW_ENCRYPT

// ESPNOW primary master key
// ESPNOW primary master for the example to use. The length of ESPNOW primary master must be 16 bytes.
#define CONFIG_ESPNOW_PMK               "pmk1234567890123"

// ESPNOW local master key
// ESPNOW local master for the example to use. The length of ESPNOW local master must be 16 bytes.
#define CONFIG_ESPNOW_LMK               "lmk1234567890123"

// Channel (0..14)
// The channel on which sending and receiving ESPNOW data.
#define CONFIG_ESPNOW_CHANNEL           1

// Enable Long Range
// When enable long range, the PHY rate of ESP32 will be 512Kbps or 256Kbps
#define CONFIG_ESPNOW_ENABLE_LONG_RANGE 0

#if CONFIG_ESPNOW_WIFI_MODE_STATION
// Enable ESPNOW Power Save
// With ESPNOW power save enabled, chip would be able to wakeup and sleep periodically
// Notice ESP_WIFI_STA_DISCONNECTED_PM_ENABLE is essential at Wi-Fi disconnected
#define CONFIG_ESPNOW_ENABLE_POWER_SAVE 0

#if CONFIG_ESPNOW_ENABLE_POWER_SAVE
// ESPNOW wake window, unit in millisecond (0..65535)
#define CONFIG_ESPNOW_WAKE_WINDOW   50

// ESPNOW wake interval, unit in millisecond (1..65535)
#define CONFIG_ESPNOW_WAKE_INTERVAL 100
#endif
#endif

//////////////////////////////////////////////////////////////////////////////////////

/* ESPNOW can work in both station and softap mode. It is configured in menuconfig. */
#define ESPNOW_WIFI_MODE WIFI_MODE_STA
#define ESPNOW_WIFI_IF   WIFI_IF_STA

extern uint16_t pingInterval;
extern uint8_t s_broadcast_mac[6];

enum espnow_data_type_t : uint8_t {
    ESP_DATA_TYPE_JOIN_ANNOUNCEMENT, /* payload type: payload_node_info_t */
    ESP_DATA_TYPE_STATE_UPDATE,      /* payload type: payload_node_info_t */
    ESP_DATA_TYPE_PING_PONG,         /* payload type: payload_ping_pong_t */
    ESP_DATA_TYPE_COMMAND,
    ESP_DATA_TYPE_MAX
};

enum node_type_t : uint8_t {
    NODE_TYPE_BUZZER     = 0,
    NODE_TYPE_CONTROLLER = 1
};

typedef struct {
    uint8_t modifiers;
    uint8_t scan_code;
} __attribute__((packed)) key_config_t;

typedef struct {
    struct {
        uint32_t buzzer_active_remaining_ms;
    } __attribute__((packed)) mode_default;
    struct {
        uint16_t seed;
        uint16_t game_config_crc;
        uint16_t current_sequence_length;
        uint16_t current_sequence_correct;
        unsigned long time_since_state_change;
    } __attribute__((packed)) mode_simon_says;
} __attribute__((packed)) mode_specific_state_t;

typedef struct {
    uint8_t version; /* Must match CONFIG_VERSION */
    node_type_t node_type;
    uint8_t battery_percent;
    uint32_t battery_voltage;
    color_t color;
    uint8_t rgb[3];
    key_config_t key_config;
    node_state_t current_state;
    node_mode_t current_mode;
    node_mode_state_t current_mode_state;
    mode_specific_state_t mode_specific_state;
} __attribute__((packed)) payload_node_info_t;

typedef uint8_t mac_addr_t[ESP_NOW_ETH_ALEN];

typedef struct {
    mac_addr_t mac_addr;             // The peer's MAC address
    unsigned long last_seen;         // The last millis() that we received a (non-ping) packet from this peer
    unsigned long last_sent_ping_us; // Last micros() that we sent a ping to this peer
    uint16_t latency_us;             // The RTT latency in us
    int8_t rssi;                     // The RSSI
    boolean valid_version;           // Whether or not the peer has a valid version (i.e. communication is possible)
    payload_node_info_t node_info;   // The peer's last known node info (i.e. state)
} __attribute__((packed)) peer_data_t;

#define BLE_ATT_MTU        517 // 3 bytes header + 514 bytes payload
#define BLE_ATT_VALUE_MAX  512 // Maximum length of an attribute value (Bluetooth spec)
#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#define PEER_DATA_TABLE_ENTRIES (MIN(ESP_NOW_MAX_TOTAL_PEER_NUM, (BLE_ATT_VALUE_MAX / sizeof(peer_data_t))))
extern peer_data_t peer_data_table[PEER_DATA_TABLE_ENTRIES];
extern mac_addr_t my_mac_addr;

inline bool is_controller(const peer_data_t *peer) {
    return memcmp(peer->mac_addr, s_broadcast_mac, ESP_NOW_ETH_ALEN) != 0 && /* Unused entry */
           peer->valid_version && peer->node_info.node_type == NODE_TYPE_CONTROLLER;
}

enum ping_pong_stage_t : uint8_t {
    PING_PONG_STAGE_PING,
    PING_PONG_STAGE_PONG,
    PING_PONG_STAGE_DATA1,
    PING_PONG_STAGE_DATA2
};

typedef struct {
    ping_pong_stage_t stage; /* 0: ping, 1: pong, 2: data1, 3: data2 */
    uint16_t latency_us;     /* measured latency (data1: ping to pong, data2: pong to data1) */
    int8_t rssi;             /* measured latency of last packet */
} __attribute__((packed)) payload_ping_pong_t;

enum command_t : uint8_t {
    COMMAND_SET_PING_INTERVAL = 0x10,
    COMMAND_SET_COLOR         = 0x20,
    COMMAND_SET_GAME_CONFIG   = 0x21,
    COMMAND_SET_KEY_CONFIG    = 0x22,
    COMMAND_FORCE_BUZZ        = 0x30,
    COMMAND_SET_INACTIVE      = 0x31,
    COMMAND_SET_ACTIVE        = 0x32,
    COMMAND_REJECT_BUZZ       = 0x33, /* Sent by the controller if another buzzer was first */
    COMMAND_RESET             = 0x40,
    COMMAND_SHUTDOWN          = 0x50,
    COMMAND_SET_MODE          = 0x60,
};

typedef struct {
    command_t command;
    union {
        struct {
            color_t color;
            uint8_t rgb[3];
        } __attribute__((packed)) set_color;
        game_config_t game_config;
        key_config_t key_config;
        node_mode_t mode;
        struct {
            uint32_t remaining_ms; /* How long the winner stays lit */
        } __attribute__((packed)) reject_buzz;
        uint8_t raw[0];
    } __attribute__((packed)) args;
} __attribute__((packed)) payload_command_t;

typedef union {
    payload_node_info_t node_info;
    payload_ping_pong_t ping_pong;
    payload_command_t command;
    uint8_t raw[0];
} __attribute__((packed)) espnow_data_payload_t;

/* User defined field of ESPNOW data in this example. */
typedef struct {
    espnow_data_type_t type;
    espnow_data_payload_t payload;
} __attribute__((packed)) espnow_data_t;

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t get_peer_info(const uint8_t *mac_addr, peer_data_t **data);
void comm_setup();
void update_my_info();

void send_state_update();
void send_last_state_to_controllers();
void schedule_state_update();
void send_scheduled_state_update();

void reset_shutdown_timer();
/* Lets the comm task execute a command. For all other tasks, so that only the comm task changes the state. */
bool queue_command(const uint8_t *mac_addr, const payload_command_t *command, uint32_t len);
/* received_as_broadcast: the command came in by radio and was sent to all nodes */
boolean executeCommand(uint8_t mac_addr[6], payload_command_t *command, uint32_t len, bool received_as_broadcast = false);

#ifdef __cplusplus
}
#endif
