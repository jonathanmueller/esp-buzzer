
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
extern volatile unsigned long time_of_last_state_update; /* Own or received */
extern uint8_t s_broadcast_mac[6];

enum espnow_data_type_t : uint8_t {
    ESP_DATA_TYPE_JOIN_ANNOUNCEMENT, /* payload type: payload_node_info_t */
    ESP_DATA_TYPE_STATE_UPDATE,      /* payload type: payload_node_info_t */
    ESP_DATA_TYPE_PING_PONG,         /* payload type: payload_ping_pong_t */
    ESP_DATA_TYPE_COMMAND,           /* payload type: payload_command_t */
    ESP_DATA_TYPE_DEBUG_LOG,         /* debug_log_packet_t */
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

/* Only the part of the current mode is valid */
typedef union {
    struct {
        uint32_t buzzer_active_remaining_ms;
        uint16_t last_buzz_id;       /* Random for every buzz, 0: no buzz yet or rejected. Without a controller, the lower one wins. */
        uint16_t ms_since_last_buzz; /* 65535: that long ago or longer */
    } __attribute__((packed)) mode_default;
    struct {
        uint16_t seed;
        uint16_t game_crc; /* Participants and their seeds */
        uint16_t current_sequence_length;
        uint16_t current_sequence_correct;
        unsigned long time_since_state_change;
    } __attribute__((packed)) mode_simon_says;
} __attribute__((packed)) mode_specific_state_t;

typedef struct {
    node_type_t node_type;
    uint8_t battery_percent;
    uint16_t battery_voltage; /* [mV] */
    color_t color;
    uint8_t rgb[3];
    key_config_t key_config;
    node_state_t current_state;
    node_mode_t current_mode;
    node_mode_state_t current_mode_state;
    uint16_t game_config_crc; /* Tells the controller who has a different game config */
    mode_specific_state_t mode_specific_state;
} __attribute__((packed)) payload_node_info_t;

typedef uint8_t mac_addr_t[ESP_NOW_ETH_ALEN];

typedef struct {
    mac_addr_t mac_addr;           // The peer's MAC address
    unsigned long last_seen;       // The last millis() that we received a (non-ping) packet from this peer
    uint16_t latency_us;           // The RTT latency in us
    int8_t rssi;                   // The RSSI
    uint8_t version;               // The peer's VERSION_CODE
    payload_node_info_t node_info; // The peer's last known node info (i.e. state), all zeros if the version is different
} __attribute__((packed)) peer_data_t;

/* The website reads these structs as well (util.tsx). Increment VERSION_CODE when changing them. */
static_assert(sizeof(payload_node_info_t) == 27);
static_assert(sizeof(peer_data_t) == 41);

#define BLE_ATT_MTU        517 // 3 bytes header + 514 bytes payload
#define BLE_ATT_VALUE_MAX  512 // Maximum length of an attribute value (Bluetooth spec)
#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#define PEER_DATA_TABLE_ENTRIES (MIN(ESP_NOW_MAX_TOTAL_PEER_NUM, (BLE_ATT_VALUE_MAX / sizeof(peer_data_t))))
extern peer_data_t peer_data_table[PEER_DATA_TABLE_ENTRIES];
extern mac_addr_t my_mac_addr;

inline bool is_compatible(const peer_data_t *peer) {
    return peer->version == VERSION_CODE;
}

inline bool is_controller(const peer_data_t *peer) {
    return memcmp(peer->mac_addr, s_broadcast_mac, ESP_NOW_ETH_ALEN) != 0 && /* Unused entry */
           is_compatible(peer) && peer->node_info.node_type == NODE_TYPE_CONTROLLER;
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
    COMMAND_SHOW_DEBUG_LOG    = 0x70, /* The website repeats it as long as it shows the log */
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
    /* Other firmware versions read these two as well, so they must stay in front */
    espnow_data_type_t type;
    uint8_t version; /* Must match VERSION_CODE */

    espnow_data_payload_t payload;
} __attribute__((packed)) espnow_data_t;

/* Starts like espnow_data_t, but only as much text is sent as there is */
typedef struct {
    espnow_data_type_t type;
    uint8_t version;

    uint8_t sequence; /* Increases with every packet, so a gap means lost lines */
    uint32_t time;    /* millis() of the sender, same clock as in the lines */
    char text[ESP_NOW_MAX_DATA_LEN - 7];
} __attribute__((packed)) debug_log_packet_t;
static_assert(sizeof(debug_log_packet_t) == ESP_NOW_MAX_DATA_LEN);

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t get_peer_info(const uint8_t *mac_addr, peer_data_t **data);
void comm_setup();
void update_my_info();

void send_state_update();
void send_last_state_to_controllers();
void schedule_state_update(); /* For everything that several devices do at the same time */
void send_scheduled_state_update();

void reset_shutdown_timer();
/* Lets the comm task execute a command. For all other tasks, so that only the comm task changes the state. */
bool queue_command(const uint8_t *mac_addr, const payload_command_t *command, uint32_t len);
/* sender: who sent the command by radio, NULL if it came from USB or Bluetooth
 * received_as_broadcast: the command came in by radio and was sent to all nodes */
boolean executeCommand(uint8_t mac_addr[6], payload_command_t *command, uint32_t len, const uint8_t *sender = NULL, bool received_as_broadcast = false);

#ifdef __cplusplus
}
#endif
