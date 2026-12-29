import { Buffer } from 'buffer';
import { arr_peer_data_t, command_t, game_config_t, peer_data_t, UUID_CHARACTERISTIC_DEBUG_LOG, UUID_CHARACTERISTIC_EXEC_COMMAND, UUID_CHARACTERISTIC_GAME_CONFIG, UUID_CHARACTERISTIC_PEER_LIST, UUID_CHARACTERISTIC_VERSION, UUID_SERVICE } from "../util";
import BuzzerDevice from "./BuzzerDevice";

const toBuffer = (data: DataView) => Buffer.from(data.buffer, data.byteOffset, data.byteLength);

export class BTBuzzerDevice implements BuzzerDevice {
    readonly type = "bluetooth";
    device: BluetoothDevice;
    deviceVersion: number = 0;

    peerListCharacteristic?: BluetoothRemoteGATTCharacteristic;
    execCommandCharacteristic?: BluetoothRemoteGATTCharacteristic;
    gameConfigCharacteristic?: BluetoothRemoteGATTCharacteristic;
    debugLogCharacteristic?: BluetoothRemoteGATTCharacteristic;

    constructor(device: BluetoothDevice) {
        this.device = device;
    }

    async connect(): Promise<void> {
        if (!this.device.gatt) { throw new Error("Bluetooth-Gerät nicht erreichbar"); }

        const server = await this.device.gatt.connect();
        const service = await server.getPrimaryService(UUID_SERVICE);
        const versionCharacteristic = await service.getCharacteristic(UUID_CHARACTERISTIC_VERSION);
        this.peerListCharacteristic = await service.getCharacteristic(UUID_CHARACTERISTIC_PEER_LIST);
        this.execCommandCharacteristic = await service.getCharacteristic(UUID_CHARACTERISTIC_EXEC_COMMAND);
        this.gameConfigCharacteristic = await service.getCharacteristic(UUID_CHARACTERISTIC_GAME_CONFIG);
        this.debugLogCharacteristic = await service.getCharacteristic(UUID_CHARACTERISTIC_DEBUG_LOG);

        this.deviceVersion = (await versionCharacteristic.readValue()).getUint8(0);
    }

    async disconnect(): Promise<void> {
        this.device.gatt?.disconnect();
    }

    getDeviceVersion(): number { return this.deviceVersion; }

    async getGameConfig(): Promise<game_config_t> {
        if (!this.gameConfigCharacteristic) { throw new Error("No game config characteristic"); }

        return new game_config_t(toBuffer(await this.gameConfigCharacteristic.readValue()), true);
    }

    async getPeers(): Promise<peer_data_t[]> {
        if (!this.peerListCharacteristic) { throw new Error("No peer list characteristic"); }

        return new arr_peer_data_t(toBuffer(await this.peerListCharacteristic.readValue())).peer_data_t;
    }

    async getDebugLog(): Promise<Buffer> {
        if (!this.debugLogCharacteristic) { throw new Error("No debug log characteristic"); }

        return toBuffer(await this.debugLogCharacteristic.readValue());
    }

    async sendCommand(mac_addr: Uint8Array, command: command_t, args: Iterable<number> = []): Promise<void> {
        if (!this.execCommandCharacteristic) { throw new Error("No command characteristic"); }

        await this.execCommandCharacteristic.writeValue(new Uint8Array([...mac_addr, command, ...args]));
    }
}

export default BTBuzzerDevice;
