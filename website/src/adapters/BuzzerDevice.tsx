import { command_t, game_config_t, peer_data_t } from "../util";

export type ConnectionType = "usb" | "bluetooth";

export interface BuzzerDevice {
    readonly type: ConnectionType;

    connect(): Promise<void>;
    disconnect(): Promise<void>;

    getDeviceVersion(): number;

    /** undefined if the connection type can not read the config */
    getGameConfig(): Promise<game_config_t | undefined>;

    getPeers(): Promise<peer_data_t[]>;

    sendCommand(mac_addr: Uint8Array, command: command_t, args?: Iterable<number>): Promise<void>;
};

export default BuzzerDevice;
