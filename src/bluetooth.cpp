#include "bluetooth.h"
#include "_config.h"
#include "battery.h"
#include "comm.h"
#include "led.h"
#include "nvm.h"
#include "esp32-hal-log.h"
#include <BLE.h>

#define FASTLED_INTERNAL
#include <FastLED.h>

// Generated using https://www.uuidgenerator.net/
#define UUID_SERVICE                     "20d86bb5-f515-4671-8a88-32fddb20920c"
#define UUID_CHARACTERISTIC_VERSION      "4d3c98dc-2970-496a-bc20-c1295abc9730"
#define UUID_CHARACTERISTIC_EXEC_COMMAND "d384392d-e53e-4c21-a598-f7bf8ccfcb66"
#define UUID_CHARACTERISTIC_PEER_LIST    "f7551fb0-05c3-4dff-a944-4980f40779e1"
#define UUID_CHARACTERISTIC_GAME_CONFIG  "8058af4e-3603-49ca-8cb2-ac95255d2220"

#define UUID_CHARACTERISTIC_DEBUG_LOG    "e745aefa-9a3a-4c0d-91e9-3938323c7a74"

#define UUID_SERVICE_BATTERY             "180f"
#define UUID_CHARACTERISTIC_BATTERY      "2a19"

// Format "opaque structure" of the presentation format descriptor (0x2904), not defined by the BLE library
#define FORMAT_OPAQUE 27

static uint8_t connected_clients = 0;

static void onConnect(BLEServer &server, const BLEConnInfo &conn) {
    connected_clients++;
    BLE.startAdvertising();
}

static void onDisconnect(BLEServer &server, const BLEConnInfo &conn, uint8_t reason) {
    if (connected_clients > 0) {
        connected_clients--;
    }
}

static void onExecCommand(BLECharacteristic &characteristic, const BLEConnInfo &conn) {
    struct {
        uint8_t dst_mac_addr[6];
        payload_command_t command;
    } __attribute__((packed)) value = {};

    size_t len          = 0;
    const uint8_t *data = characteristic.getValue(&len);
    log_v("Received command via bluetooth (%u bytes)...", len);

    if (data != nullptr && len > sizeof(value.dst_mac_addr) && len <= sizeof(value)) {
        memcpy(&value, data, len);
        queue_command(value.dst_mac_addr, &value.command, len - sizeof(value.dst_mac_addr));
    }
}

static void onReadPeerList(BLECharacteristic &characteristic, const BLEConnInfo &conn) {
    update_my_info();
    characteristic.setValue((const uint8_t *)peer_data_table, sizeof(peer_data_table));
}

static void onReadGameConfig(BLECharacteristic &characteristic, const BLEConnInfo &conn) {
    characteristic.setValue((const uint8_t *)&nvm_data.game_config, sizeof(nvm_data.game_config));
}

static void onReadDebugLog(BLECharacteristic &characteristic, const BLEConnInfo &conn) {
    uint8_t debug_log[DEBUG_LOG_CHUNK_SIZE];
    size_t len = read_debug_log(debug_log, sizeof(debug_log));
    characteristic.setValue(debug_log, len);
}

static void onReadBattery(BLECharacteristic &characteristic, const BLEConnInfo &conn) {
    characteristic.setValue(&battery_percent_rounded, 1);
}

static const uint8_t _VERSION_CODE = VERSION_CODE;

static void describe(BLECharacteristic &characteristic, const char *description, uint8_t format) {
    characteristic.setDescription(description);

    // Format, exponent, unit (0x2700 = unitless), namespace (1 = Bluetooth SIG), description
    const uint8_t presentation[] = { format, 0, 0x00, 0x27, 1, 0, 0 };
    characteristic.createDescriptor(BLEUUID((uint16_t)0x2904), BLEPermission::ReadOpen, sizeof(presentation))
        .setValue(presentation, sizeof(presentation));
}

void bluetooth_init() {
}

unsigned long bluetooth_last_connected = 0;

void bluetooth_start() {
    if (BLE.isInitialized()) {
        return;
    }

    log_d("Starting bluetooth...");

    char name[32];
    snprintf(name, sizeof(name), "Buzzer %s %02X:%02X", get_color_name(), my_mac_addr[4], my_mac_addr[5]);

    BTStatus status = BLE.begin(name);
    if (!status) {
        log_e("Could not start bluetooth: %s", status.toString());
        return;
    }
    // The peer list needs many packets with the default MTU
    BLE.setMTU(BLE_ATT_MTU);

    connected_clients = 0;
    BLEServer server  = BLE.createServer();
    server.onConnect(onConnect);
    server.onDisconnect(onDisconnect);

    BLEService service = server.createService(BLEUUID(UUID_SERVICE));

    BLECharacteristic version = service.createCharacteristic(BLEUUID(UUID_CHARACTERISTIC_VERSION), BLEProperty::Read, BLEPermission::ReadOpen);
    describe(version, "Communication Version", BLEDescriptor::FORMAT_UINT8);
    version.setValue(&_VERSION_CODE, 1);

    BLECharacteristic execCommand = service.createCharacteristic(BLEUUID(UUID_CHARACTERISTIC_EXEC_COMMAND), BLEProperty::Write, BLEPermission::WriteOpen);
    describe(execCommand, "Execute Command", FORMAT_OPAQUE);
    execCommand.onWrite(onExecCommand);

    BLECharacteristic peerList = service.createCharacteristic(BLEUUID(UUID_CHARACTERISTIC_PEER_LIST), BLEProperty::Read, BLEPermission::ReadOpen);
    describe(peerList, "Peer List", FORMAT_OPAQUE);
    peerList.onRead(onReadPeerList);

    BLECharacteristic gameConfig = service.createCharacteristic(BLEUUID(UUID_CHARACTERISTIC_GAME_CONFIG), BLEProperty::Read, BLEPermission::ReadOpen);
    describe(gameConfig, "Game Config", FORMAT_OPAQUE);
    gameConfig.onRead(onReadGameConfig);

    BLECharacteristic debugLog = service.createCharacteristic(BLEUUID(UUID_CHARACTERISTIC_DEBUG_LOG), BLEProperty::Read, BLEPermission::ReadOpen);
    describe(debugLog, "Debug Log", FORMAT_OPAQUE);
    debugLog.onRead(onReadDebugLog);

    BLEService batteryService = server.createService(BLEUUID(UUID_SERVICE_BATTERY));
    BLECharacteristic battery = batteryService.createCharacteristic(BLEUUID(UUID_CHARACTERISTIC_BATTERY), BLEProperty::Read, BLEPermission::ReadOpen);
    describe(battery, "Battery Level", BLEDescriptor::FORMAT_UINT8);
    battery.onRead(onReadBattery);

    status = server.start();
    if (!status) {
        log_e("Could not start GATT server: %s", status.toString());
        BLE.end();
        return;
    }

    BLEAdvertising advertising = BLE.getAdvertising();
    advertising.addServiceUUID(BLEUUID(UUID_SERVICE));
    advertising.setScanResponse(true);
    advertising.setMinPreferred(0x06); // functions that help with iPhone connections issue
    advertising.setMinPreferred(0x12);

    status = BLE.startAdvertising();
    if (!status) {
        log_e("Could not start advertising: %s", status.toString());
    }
    bluetooth_last_connected = millis();
}

void bluetooth_stop() {
    if (!BLE.isInitialized()) {
        return;
    }

    log_d("Stopping bluetooth...");
    BLE.stopAdvertising();
    BLE.end();
    connected_clients = 0;
}

bool bluetooth_connected() {
    return connected_clients > 0;
}

void bluetooth_set_state(bool state) {
    if (state) {
        bluetooth_start();
    } else {
        bluetooth_stop();
    }
}

void bluetooth_loop() {
    unsigned long time = millis();
    if (bluetooth_connected()) {
        bluetooth_last_connected = time;
        reset_shutdown_timer();
    }

    if ((time > bluetooth_last_connected) && (time - bluetooth_last_connected) > BLUETOOTH_AUTO_DISABLE_TIME) {
        if (BLE.isInitialized()) {
            log_d("Disabling bluetooth due to no connection.");
            bluetooth_stop();
        }
    }
}