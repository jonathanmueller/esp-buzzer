import Struct, { ExtractType, typed } from "typed-struct";
export const BROADCAST_MAC = new Uint8Array([0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF]);

export const EXPECTED_DEVICE_VERSION = 0x16;
export const PEER_DATA_TABLE_ENTRIES = 12;

export const UUID_SERVICE = "20d86bb5-f515-4671-8a88-32fddb20920c";
export const UUID_CHARACTERISTIC_VERSION = "4d3c98dc-2970-496a-bc20-c1295abc9730";
export const UUID_CHARACTERISTIC_EXEC_COMMAND = "d384392d-e53e-4c21-a598-f7bf8ccfcb66";
export const UUID_CHARACTERISTIC_PEER_LIST = "f7551fb0-05c3-4dff-a944-4980f40779e1";
export const UUID_CHARACTERISTIC_GAME_CONFIG = "8058af4e-3603-49ca-8cb2-ac95255d2220";
export const UUID_CHARACTERISTIC_DEBUG_LOG = "e745aefa-9a3a-4c0d-91e9-3938323c7a74";

/* 1 byte whether there is more, then any number of debug_log_entry_t with their text */
export const DEBUG_LOG_CHUNK_SIZE = 512;

export function isBroadcastMac(mac_addr: Uint8Array) {
    return mac_addr.every(x => x === 0xFF);
};

export function isZeroMac(mac_addr: Uint8Array) {
    return mac_addr.every(x => x === 0x00);
}

export enum node_state_t {
    STATE_DEFAULT,
    STATE_SHUTDOWN,
    STATE_SHOW_BATTERY,
    STATE_CONFIG
};

export enum usb_request_t {
    USB_REQUEST_VENDOR_DEVICE_VERSION = 0x00,
    USB_REQUEST_VENDOR_DEVICE_CONFIG = 0x10,
    USB_REQUEST_VENDOR_DEVICE_NETWORK_INFO = 0x20,
    USB_REQUEST_VENDOR_DEVICE_SEND_COMMAND = 0x30,
    USB_REQUEST_VENDOR_DEVICE_DEBUG_LOG = 0x40,
}

export enum command_t {
    COMMAND_SET_PING_INTERVAL = 0x10,
    COMMAND_SET_COLOR = 0x20,
    COMMAND_SET_GAME_CONFIG = 0x21,
    COMMAND_SET_KEY_CONFIG = 0x22,
    COMMAND_FORCE_BUZZ = 0x30,
    COMMAND_SET_INACTIVE = 0x31,
    COMMAND_SET_ACTIVE = 0x32,
    COMMAND_RESET = 0x40,
    COMMAND_SHUTDOWN = 0x50,
    COMMAND_SET_MODE = 0x60,
    COMMAND_SHOW_DEBUG_LOG = 0x70,
};

export enum node_mode_t {
    MODE_DEFAULT = 0,
    MODE_SIMON_SAYS = 1,
};

export enum node_state_default_t {
    MODE_DEFAULT_STATE_IDLE = 0,
    MODE_DEFAULT_STATE_DISABLED = 1,
    MODE_DEFAULT_STATE_BUZZER_ACTIVE = 2,
    MODE_DEFAULT_STATE_BUZZER_FORCED = 3
};

/* Same bits as in the HID standard */
export enum key_modifier_t {
    LEFT_CTRL = (1 << 0),
    LEFT_SHIFT = (1 << 1),
    LEFT_ALT = (1 << 2),
    LEFT_GUI = (1 << 3),
    RIGHT_CTRL = (1 << 4),
    RIGHT_SHIFT = (1 << 5),
    RIGHT_ALT = (1 << 6),
    RIGHT_GUI = (1 << 7),

    ALL_CTRL = LEFT_CTRL | RIGHT_CTRL,
    ALL_SHIFT = LEFT_SHIFT | RIGHT_SHIFT,
    ALL_ALT = LEFT_ALT | RIGHT_ALT,
    ALL_GUI = LEFT_GUI | RIGHT_GUI
};

export enum node_type_t {
    NODE_TYPE_BUZZER = 0,
    NODE_TYPE_CONTROLLER = 1,
}

export const key_config_t = new Struct('key_config_t')
    .UInt8('modifiers')
    .UInt8('scan_code')
    .compile();
export type key_config_t = ExtractType<typeof key_config_t>;

export const mode_default_specific_state_t = new Struct('mode_default_specific_state_t')
    .UInt32LE('buzzer_active_remaining_ms')
    .UInt16LE('last_buzz_id')
    .UInt16LE('ms_since_last_buzz')
    .compile();
export type mode_default_specific_state_t = ExtractType<typeof mode_default_specific_state_t>;

/* A union in the firmware: only valid if current_mode is MODE_DEFAULT, Simon Says needs all 12 bytes */
export const mode_specific_state_t = new Struct('mode_specific_state_t')
    .Struct('mode_default', mode_default_specific_state_t)
    .UInt8Array('unused', 4)
    .compile();
export type mode_specific_state_t = ExtractType<typeof mode_specific_state_t>;

export const node_info_t = new Struct('node_info_t')
    .UInt8('node_type', typed<node_type_t>())
    .UInt8('battery_percent')
    .UInt16LE('battery_voltage')
    .UInt8('color')
    .UInt8Array('rgb', 3)
    .Struct('key_config', key_config_t)
    .UInt8('current_state', typed<node_state_t>())
    .UInt8('current_mode', typed<node_mode_t>())
    .UInt8('current_mode_state')
    .UInt16LE('game_config_crc')
    .Struct('mode_specific_state', mode_specific_state_t)
    .compile();
export type node_info_t = ExtractType<typeof node_info_t>;

export const peer_data_t = new Struct('peer_data_t')
    .UInt8Array('mac_addr', 6)
    .UInt32LE('last_seen')
    .UInt16LE('latency_us')
    .Int8('rssi')
    .UInt8('version')
    .Struct('node_info', node_info_t)
    .compile();
export type peer_data_t = ExtractType<typeof peer_data_t>;

/* The text comes right after it */
export const debug_log_entry_t = new Struct('debug_log_entry_t')
    .UInt8Array('mac_addr', 6)
    .UInt32LE('age_ms')     // How long ago the text was received
    .UInt8('sequence')      // Increases with every entry of a device, so a gap means lost lines
    .UInt32LE('time')       // Clock of the device when it sent the text, same as in the lines
    .UInt8('text_len')
    .compile();
export type debug_log_entry_t = ExtractType<typeof debug_log_entry_t>;

export enum led_effect_t {
    EFFECT_NONE,            // Only increase brightness
    EFFECT_FLASH_WHITE,     // Flash with a bright white light
    EFFECT_FLASH_BASE_COLOR // Flash with the buzzer's base color
};

export const game_config_t = new Struct('game_config_t')
    .UInt16LE('buzzer_active_time')                 // [ms] Duration the buzzer is kept active (0: singular event, 65535: never reset)
    .UInt16LE('deactivation_time_after_buzzing')    // [ms] Duration the buzzer is deactivated after buzzer_active_time has passed (0: can press again immediately, 65535: keep disabled forever)
    .UInt8('buzz_effect', typed<led_effect_t>())    // The effect to play when pressing the buzzer
    .Boolean8('can_buzz_while_other_is_active')     // Whether or not we can buzz while another buzzer is active
    .Boolean8('must_release_before_pressing')       // Whether or not we have to release the buzzer before pressing to register
    .UInt16LE('crc')                                // CRC-16/GENIBUS of the game config (using esp_rom_crc16_be over all previous bytes)
    .compile();
export type game_config_t = ExtractType<typeof game_config_t>;


export const arr_peer_data_t = new Struct('arr_peer_data_t')
    .StructArray('peer_data_t', peer_data_t)
    .compile();
export type arr_peer_data_t = ExtractType<typeof arr_peer_data_t>;

export const USB_CODES = {
    classes: {
        0x00: "Use class information in the Interface Descriptors",
        0x01: "Audio",
        0x02: "Communications and Communications Device Class (CDC) Control",
        0x03: "Human Interface Device (HID)",
        0x05: "Physical",
        0x06: "Image",
        0x07: "Printer",
        0x08: "Mass Storage (MSD)",
        0x09: "8Hub",
        0x0A: "CDC-Data",
        0x0B: "Smart Card",
        0x0D: "Content Security",
        0x0E: "Video",
        0x0F: "Personal Healthcare",
        0x10: "Audio/Video Devices",
        0x11: "Billboard Device Class",
        0xDC: "Diagnostic Device",
        // 0x0E:	"Wireless Controller",
        0xEF: "Miscellaneous",
        0xFE: "Application Specific",
        0xFF: "Vendor Specific"
    }
};

export const INTERFACE_CLASS_CDC = 0x0A; // CDC-Data
export const INTERFACE_CLASS_VENDOR = 0xFF; // Vendor

/* Colors a buzzer can report by index (color_t), 255 means RGB */
export const LED_COLORS = ['#ff0000', '#ffff00', '#ff4500', '#008000', '#008080', '#000080', '#800080', '#ffffff'];
