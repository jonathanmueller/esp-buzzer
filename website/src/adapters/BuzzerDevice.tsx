import type { Buffer } from "buffer";
import { command_t, game_config_t, peer_data_t } from "../util";

export type ConnectionType = "usb" | "bluetooth";

export interface BuzzerDevice {
    readonly type: ConnectionType;

    connect(): Promise<void>;
    disconnect(): Promise<void>;

    getDeviceVersion(): number;

    getGameConfig(): Promise<game_config_t>;

    getPeers(): Promise<peer_data_t[]>;

    /** The next chunk of the debug log */
    getDebugLog(): Promise<Buffer>;

    sendCommand(mac_addr: Uint8Array, command: command_t, args?: Iterable<number>): Promise<void>;
};

export default BuzzerDevice;
