import { Buffer } from "buffer";
import { arr_peer_data_t, command_t, DEBUG_LOG_CHUNK_SIZE, game_config_t, INTERFACE_CLASS_VENDOR, peer_data_t, PEER_DATA_TABLE_ENTRIES, usb_request_t } from "../util";
import BuzzerDevice from "./BuzzerDevice";

export class USBBuzzerDevice implements BuzzerDevice {
    readonly type = "usb";
    device: USBDevice;
    deviceVersion: number = 0;

    constructor(device: USBDevice) {
        this.device = device;
    }

    async connect(): Promise<void> {
        if (!this.device.opened) {
            await this.device.open();
        }
        if (!this.device.configuration) {
            await this.device.selectConfiguration(this.device.configurations[0].configurationValue);
        }

        const vendorInterface = this.device.configuration?.interfaces.find(itf => itf.alternate.interfaceClass === INTERFACE_CLASS_VENDOR);
        if (!vendorInterface) { throw new Error("Kein Buzzer-Controller"); }
        if (!vendorInterface.claimed) {
            await this.device.claimInterface(vendorInterface.interfaceNumber);
        }

        this.deviceVersion = (await this.read(usb_request_t.USB_REQUEST_VENDOR_DEVICE_VERSION, 0, 1)).readUInt8(0);
    }

    async disconnect(): Promise<void> {
        await this.device.close();
    }

    getDeviceVersion(): number { return this.deviceVersion; }

    async getGameConfig(): Promise<game_config_t> {
        return new game_config_t(await this.read(usb_request_t.USB_REQUEST_VENDOR_DEVICE_CONFIG, command_t.COMMAND_SET_GAME_CONFIG, game_config_t.baseSize), true);
    }

    async getPeers(): Promise<peer_data_t[]> {
        return new arr_peer_data_t(await this.read(usb_request_t.USB_REQUEST_VENDOR_DEVICE_NETWORK_INFO, 0, peer_data_t.baseSize * PEER_DATA_TABLE_ENTRIES)).peer_data_t;
    }

    getDebugLog(): Promise<Buffer> {
        return this.read(usb_request_t.USB_REQUEST_VENDOR_DEVICE_DEBUG_LOG, 0, DEBUG_LOG_CHUNK_SIZE);
    }

    async sendCommand(mac_addr: Uint8Array, command: command_t, args: Iterable<number> = []): Promise<void> {
        const result = await this.device.controlTransferOut({
            requestType: "vendor",
            recipient: "device",
            request: usb_request_t.USB_REQUEST_VENDOR_DEVICE_SEND_COMMAND,
            value: 0,
            index: 0
        }, new Uint8Array([...mac_addr, command, ...args]));

        if (result.status !== "ok") { throw new Error("Änderung nicht übernommen"); }
    }

    private async read(request: usb_request_t, value: number, length: number): Promise<Buffer> {
        const { status, data } = await this.device.controlTransferIn({ requestType: "vendor", recipient: "device", request, value, index: 0 }, length);

        if (status !== "ok" || !data) { throw new Error("Controller antwortet nicht"); }
        return Buffer.from(data.buffer, data.byteOffset, data.byteLength);
    }
}

export default USBBuzzerDevice;
