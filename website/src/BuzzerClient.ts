import { crc16ccitt } from "crc";
import { useSyncExternalStore } from "react";
import BTBuzzerDevice from "./adapters/BTBuzzerDevice";
import BuzzerDevice, { ConnectionType } from "./adapters/BuzzerDevice";
import USBBuzzerDevice from "./adapters/USBBuzzerDevice";
import { debugLog } from "./DebugLog";
import { BROADCAST_MAC, command_t, EXPECTED_DEVICE_VERSION, game_config_t, isBroadcastMac, isZeroMac, key_config_t, LED_COLORS, led_effect_t, node_mode_t, node_state_default_t, node_type_t, peer_data_t, UUID_SERVICE } from "./util";

const USB_VENDOR_ID = 0xcafe;
/* The device itself treats a zero address as its own */
const CONNECTED_DEVICE_MAC = new Uint8Array(6);

const POLL_MS = 250;
const POLL_PENDING_MS = 50; // While waiting for a buzzer to confirm a command
const RESEND_INACTIVE_MS = 80;
/* Longer than the 200 ms report interval of a lit buzzer: activating again too early would clear a fresh buzz */
const RESEND_ACTIVE_MS = 260;
const RESEND_SLOW_MS = 1000;
const RECONNECT_MS = { usb: 1000, bluetooth: 3000 };
const ROUND_MARGIN_MS = 5000; // A lost report is only repeated with the next idle report
const SILENT_AFTER_MS = 7000; // Idle buzzers report every 2 s
const REQUEST_DEBUG_LOG_MS = 3000; // The devices stop sending their log 10 s after the last request

const isCompatible = (peer: peer_data_t) => peer.version === EXPECTED_DEVICE_VERSION;
const isBuzzing = (state: number) => state === node_state_default_t.MODE_DEFAULT_STATE_BUZZER_ACTIVE || state === node_state_default_t.MODE_DEFAULT_STATE_BUZZER_FORCED;

export type Status = "off" | "connecting" | "connected" | "lost";

export type Buzzer = {
    mac: string,
    color: string,
    key: { modifiers: number, scan_code: number; },
    mode: node_mode_t,
    /** Can be activated and deactivated: matching firmware and in default mode */
    playable: boolean,
    active: boolean,
    /** Does not react right now: deactivated, or waiting for the current buzz to end */
    blocked: boolean,
    buzzing: boolean,
    compatible: boolean,
    silent: boolean,
    rssi: number,
    battery: number,
    voltage: number,
};

export type GameConfig = {
    buzzer_active_time: number,
    deactivation_time_after_buzzing: number,
    buzz_effect: led_effect_t,
    can_buzz_while_other_is_active: boolean,
    must_release_before_pressing: boolean,
};

export type ClientState = {
    status: Status,
    type: ConnectionType,
    error: string,
    buzzers: Buzzer[],
    /** undefined until a device is connected */
    gameConfig?: GameConfig,
};

type Goal = { active: boolean, done: boolean, tries: number, nextAt: number, lastSeen: number; };

const sleep = (ms: number) => new Promise(resolve => setTimeout(resolve, ms));
const hex = (bytes: Iterable<number>, separator = "") => Array.from(bytes, x => x.toString(16).padStart(2, "0")).join(separator);
const parseMac = (mac: string) => Uint8Array.from(mac.split(":"), x => parseInt(x, 16));

function readGameConfig(config: game_config_t): GameConfig {
    const { buzzer_active_time, deactivation_time_after_buzzing, buzz_effect, can_buzz_while_other_is_active, must_release_before_pressing } = config;
    return { buzzer_active_time, deactivation_time_after_buzzing, buzz_effect, can_buzz_while_other_is_active, must_release_before_pressing };
}

/* Written by hand because typed-struct encodes true as 255, which is no valid C++ bool */
function writeGameConfig(config: GameConfig): Uint8Array {
    const bytes = new Uint8Array(game_config_t.baseSize);
    const view = new DataView(bytes.buffer);
    view.setUint16(0, config.buzzer_active_time, true);
    view.setUint16(2, config.deactivation_time_after_buzzing, true);
    view.setUint8(4, config.buzz_effect);
    view.setUint8(5, config.can_buzz_while_other_is_active ? 1 : 0);
    view.setUint8(6, config.must_release_before_pressing ? 1 : 0);
    view.setUint16(7, crc16ccitt(bytes.subarray(0, 7), 0xFFFF) ^ 0xFFFF, true);
    return bytes;
}

export class BuzzerClient {
    private state: ClientState = { status: "off", type: "usb", error: "", buzzers: [] };
    private listeners = new Set<() => void>();

    private device?: BuzzerDevice;
    private session?: object; // Replaced on every connect, so that older loops notice they are outdated
    private queue: Promise<unknown> = Promise.resolve();
    private peers = new Map<string, peer_data_t>(); // Without controllers
    private controllers: Uint8Array[] = [];
    private goals = new Map<string, Goal>();
    private broadcastActive?: boolean;
    private roundEndsAt = 0; // Until then buzzers may be blocked without having been deactivated
    private clockOffset = -Infinity; // Newest report time of the device minus local time
    private debugLogRequestedAt = -Infinity;

    subscribe = (listener: () => void) => {
        this.listeners.add(listener);
        return () => { this.listeners.delete(listener); };
    };
    getState = () => this.state;

    private setState(change: Partial<ClientState>) {
        this.state = { ...this.state, ...change };
        this.listeners.forEach(listener => listener());
    }

    // ---- Connection ----

    /** Connects to an already permitted controller now and whenever one is plugged in. */
    start() {
        navigator.usb?.addEventListener("connect", () => this.connectKnownUSB());
        navigator.usb?.addEventListener("disconnect", e => {
            if (this.device instanceof USBBuzzerDevice && e.device === this.device.device) {
                this.lost(new Error("Controller einstecken"));
            }
        });
        /* Release the controller for other tabs */
        window.addEventListener("pagehide", () => { this.disconnect(); });
        window.addEventListener("pageshow", e => { if (e.persisted) this.connectKnownUSB(); });
        this.connectKnownUSB();
    }

    private async connectKnownUSB(): Promise<boolean> {
        const known = (await navigator.usb?.getDevices())?.find(d => d.vendorId === USB_VENDOR_ID);
        if (!known || this.state.status === "connected" || this.state.status === "connecting") return false;
        if (this.state.status === "lost" && this.state.type !== "usb") return false;
        await this.connect(new USBBuzzerDevice(known));
        return true;
    }

    /** Lets the user pick a device. USB only asks if no controller is permitted yet. */
    async open(type: ConnectionType) {
        try {
            if (type === "usb") {
                if (await this.connectKnownUSB()) return;
                await this.connect(new USBBuzzerDevice(await navigator.usb.requestDevice({ filters: [{ vendorId: USB_VENDOR_ID }] })));
            } else {
                await this.connect(new BTBuzzerDevice(await navigator.bluetooth.requestDevice({ filters: [{ services: [UUID_SERVICE] }] })));
            }
        } catch (e) {
            if ((e as Error).name !== "NotFoundError") this.setState({ error: (e as Error).message }); // NotFoundError: picker was closed
        }
    }

    private async connect(device: BuzzerDevice) {
        const retry = this.state.status === "lost";
        const session = this.session = {};
        this.device = device;
        this.debugLogRequestedAt = -Infinity;
        if (!retry) debugLog.reset();
        this.setState(retry ? {} : { status: "connecting", type: device.type, error: "", buzzers: [], gameConfig: undefined });
        try {
            await device.connect();
            const version = device.getDeviceVersion();
            if (version !== EXPECTED_DEVICE_VERSION) {
                if (this.session === session) await this.disconnect(`Controller braucht Firmware ${EXPECTED_DEVICE_VERSION}`);
                return;
            }
            const config = await this.exclusive(() => device.getGameConfig());
            if (this.session !== session) {
                if (this.device !== device) await device.disconnect().catch(() => { });
                return;
            }
            if (device instanceof BTBuzzerDevice) {
                device.device.addEventListener("gattserverdisconnected", () => {
                    if (this.session === session) this.lost(new Error("Bluetooth am Buzzer einschalten"));
                });
            }
            this.clockOffset = -Infinity;
            this.setState({ status: "connected", error: "", gameConfig: readGameConfig(config) });
            this.pollLoop(session, device);
        } catch (e) {
            if (this.session === session) this.lost(e as Error);
        }
    }

    async disconnect(error = "") {
        const device = this.device;
        this.session = undefined;
        this.device = undefined;
        this.goals.clear();
        this.broadcastActive = undefined;
        this.setState({ status: "off", error, buzzers: [], gameConfig: undefined });
        await this.queue;
        await device?.disconnect().catch(() => { });
    }

    /** Keeps the last known buzzers on screen and tries to reconnect until the user disconnects. */
    private lost(error: Error) {
        const device = this.device;
        this.session = undefined;
        if (!device) return;
        device.disconnect().catch(() => { }); // Otherwise the next attempt starts on a half open connection

        const hung = device.type === "usb" && error.name === "NetworkError";
        this.setState({ status: "lost", error: hung ? "Andere Buzzer-Tabs schließen oder Controller neu einstecken" : error.message });
        setTimeout(() => {
            if (this.state.status !== "lost" || this.session || this.device !== device) return;
            if (device.type === "usb") this.retryUSB(device);
            else this.connect(device);
        }, RECONNECT_MS[device.type]);
    }

    /* The browser hands out a new USBDevice after replugging, so look it up again. start() handles plugging in. */
    private async retryUSB(device: BuzzerDevice) {
        const known = (await navigator.usb.getDevices()).find(d => d.vendorId === USB_VENDOR_ID);
        if (known && this.state.status === "lost" && !this.session && this.device === device) await this.connect(new USBBuzzerDevice(known));
    }

    /** Runs one transfer after the other, Web Bluetooth rejects overlapping ones. */
    private exclusive<T>(job: () => Promise<T>): Promise<T> {
        const result = this.queue.then(job);
        this.queue = result.catch(() => { });
        return result;
    }

    private send(mac: string | Uint8Array, command: command_t, args?: Iterable<number>) {
        return this.exclusive(async () => {
            if (!this.device) throw new Error("Nicht verbunden");
            await this.device.sendCommand(typeof mac === "string" ? parseMac(mac) : mac, command, args);
        });
    }

    /** Shows why a command failed. */
    private async attempt(job: () => Promise<unknown>) {
        try {
            await job();
            if (this.state.status === "connected" && this.state.error) this.setState({ error: "" });
            return true;
        } catch (e) {
            if (this.state.status === "connected") this.setState({ error: (e as Error).message });
            return false;
        }
    }

    // ---- Buzzers ----

    private async pollLoop(session: object, device: BuzzerDevice) {
        let failures = 0;
        while (this.session === session) {
            try {
                const peers = await this.exclusive(() => device.getPeers());
                if (this.session !== session) return;
                this.updatePeers(peers);
                await this.pursueGoals();
                await this.readDebugLog(device);
                failures = 0;
            } catch (e) {
                if (this.session !== session) return;
                if (++failures >= 3) { this.lost(e as Error); return; }
            }
            const pending = this.broadcastActive !== undefined || this.state.buzzers.some(b => b.playable && this.goals.get(b.mac)?.done === false);
            await sleep(pending ? POLL_PENDING_MS : POLL_MS);
        }
    }

    /** The devices only write a detailed log as long as it is requested regularly. */
    private async readDebugLog(device: BuzzerDevice) {
        if (!debugLog.getState().isOpen) {
            this.debugLogRequestedAt = -Infinity;
            return;
        }
        if (performance.now() - this.debugLogRequestedAt >= REQUEST_DEBUG_LOG_MS) {
            this.debugLogRequestedAt = performance.now();
            await this.send(BROADCAST_MAC, command_t.COMMAND_SHOW_DEBUG_LOG);
        }
        for (let hasMore = true; hasMore && debugLog.getState().isOpen;) {
            hasMore = debugLog.addChunk(await this.exclusive(() => device.getDebugLog()));
        }
    }

    private updatePeers(peers: peer_data_t[]) {
        this.peers.clear();
        this.controllers = [];
        for (const peer of peers) {
            if (isBroadcastMac(peer.mac_addr) || isZeroMac(peer.mac_addr)) continue;
            if (isCompatible(peer) && peer.node_info.node_type === node_type_t.NODE_TYPE_CONTROLLER) {
                this.controllers.push(peer.mac_addr);
                continue;
            }
            this.peers.set(hex(peer.mac_addr, ":"), peer);
            this.clockOffset = Math.max(this.clockOffset, peer.last_seen - performance.now());

            const { current_mode, current_mode_state, mode_specific_state } = peer.node_info;
            if (current_mode === node_mode_t.MODE_DEFAULT && isBuzzing(current_mode_state)) {
                const cooldown = this.state.gameConfig?.deactivation_time_after_buzzing ?? 0;
                this.roundEndsAt = performance.now() + mode_specific_state.mode_default.buzzer_active_remaining_ms + cooldown + ROUND_MARGIN_MS;
            }
        }
        this.updateBuzzers();
    }

    private updateBuzzers() {
        const now = performance.now() + this.clockOffset;
        this.setState({ buzzers: Array.from(this.peers, ([mac, peer]) => this.toBuzzer(mac, peer, now)) });
    }

    private toBuzzer(mac: string, peer: peer_data_t, now: number): Buzzer {
        const { node_info } = peer;
        const compatible = isCompatible(peer);
        const playable = compatible && node_info.current_mode === node_mode_t.MODE_DEFAULT;
        const goal = this.goals.get(mac);
        const isDisabled = playable && node_info.current_mode_state === node_state_default_t.MODE_DEFAULT_STATE_DISABLED;

        let active = !isDisabled;
        if (goal && !goal.done) active = goal.active;
        else if (isDisabled && performance.now() < this.roundEndsAt) active = this.state.buzzers.find(b => b.mac === mac)?.active ?? false;

        return {
            mac,
            color: node_info.color === 255 ? `#${hex(node_info.rgb)}` : LED_COLORS[node_info.color] ?? "#888888",
            key: { modifiers: node_info.key_config.modifiers, scan_code: node_info.key_config.scan_code },
            mode: node_info.current_mode,
            playable,
            active,
            blocked: playable && (isDisabled || !active),
            buzzing: playable && isBuzzing(node_info.current_mode_state),
            compatible,
            silent: now - peer.last_seen > SILENT_AFTER_MS,
            rssi: peer.rssi,
            battery: node_info.battery_percent,
            voltage: node_info.battery_voltage / 1000,
        };
    }

    setActive(mac: string, active: boolean) {
        this.goals.set(mac, { active, done: false, tries: 0, nextAt: 0, lastSeen: 0 });
        this.updateBuzzers();
    }

    /** One broadcast, so that all buzzers switch at once. pursueGoals() repeats it for those that missed it. */
    setAllActive(active: boolean) {
        this.broadcastActive = active;
        for (const { mac, playable } of this.state.buzzers) {
            if (playable) this.goals.set(mac, { active, done: false, tries: 0, nextAt: 0, lastSeen: 0 });
        }
        this.updateBuzzers();
    }

    /** Radio commands get lost, so repeat them until the buzzer reports the wanted state. */
    private async pursueGoals() {
        const command = (active: boolean) => active ? command_t.COMMAND_SET_ACTIVE : command_t.COMMAND_SET_INACTIVE;
        const markSent = (goal: Goal, peer: peer_data_t) => {
            goal.tries++;
            goal.lastSeen = peer.last_seen;
            goal.nextAt = performance.now() + (goal.tries > 10 ? RESEND_SLOW_MS : goal.active ? RESEND_ACTIVE_MS : RESEND_INACTIVE_MS);
        };
        const goals = this.state.buzzers.flatMap(({ mac, playable }) => {
            const goal = this.goals.get(mac);
            const peer = this.peers.get(mac);
            return playable && goal && peer ? [{ mac, goal, peer }] : [];
        });

        if (this.broadcastActive !== undefined) {
            const active = this.broadcastActive;
            this.broadcastActive = undefined;
            for (const { goal, peer } of goals) if (goal.active === active) markSent(goal, peer);
            await this.send(BROADCAST_MAC, command(active));
        }

        for (const { mac, goal, peer } of goals) {
            const state = peer.node_info.current_mode_state;
            const reached = goal.active === (state !== node_state_default_t.MODE_DEFAULT_STATE_DISABLED);
            if (goal.done) {
                /* A deactivated buzzer is only idle again after a restart */
                if (goal.active || state !== node_state_default_t.MODE_DEFAULT_STATE_IDLE) continue;
                goal.done = false;
                goal.tries = 0;
            }
            if (goal.tries > 0 && reached && peer.last_seen !== goal.lastSeen) { goal.done = true; continue; }
            if (performance.now() < goal.nextAt) continue;
            markSent(goal, peer);
            await this.send(mac, command(goal.active));
        }
    }

    setColor(mac: string, color: string) {
        const rgb = [1, 3, 5].map(i => parseInt(color.slice(i, i + 2), 16));
        return this.attempt(() => this.send(mac, command_t.COMMAND_SET_COLOR, [0xFF, ...rgb]));
    }

    setKey(mac: string, key: Pick<key_config_t, "modifiers" | "scan_code">) {
        return this.attempt(() => this.send(mac, command_t.COMMAND_SET_KEY_CONFIG, [key.modifiers, key.scan_code]));
    }

    setMode(mac: string, mode: node_mode_t) {
        return this.attempt(() => this.send(mac, command_t.COMMAND_SET_MODE, [mode]));
    }

    buzz(mac: string) {
        return this.attempt(() => this.send(mac, command_t.COMMAND_FORCE_BUZZ));
    }

    shutdown(mac: string) {
        return this.attempt(() => this.send(mac, command_t.COMMAND_SHUTDOWN));
    }

    shutdownAll() {
        return this.attempt(async () => {
            /* One by one, because broadcasts get lost more easily. A buzzer connected via Bluetooth is first in its own list and must be the last one to go. */
            for (const { mac } of [...this.state.buzzers].reverse()) await this.send(mac, command_t.COMMAND_SHUTDOWN);
        });
    }

    setGameConfig(config: GameConfig) {
        return this.attempt(async () => {
            const bytes = writeGameConfig(config);
            /* Controllers first, because they correct buzzers with a different config */
            const buzzers = this.state.buzzers.filter(b => b.compatible).map(b => b.mac);
            for (const mac of [...this.controllers, CONNECTED_DEVICE_MAC, ...buzzers]) {
                await this.send(mac, command_t.COMMAND_SET_GAME_CONFIG, bytes);
            }
            const device = this.device;
            const read = () => this.exclusive(async () => device?.getGameConfig());
            const isApplied = (saved: game_config_t) => writeGameConfig(readGameConfig(saved)).every((byte, i) => byte === bytes[i]);
            let saved = await read();
            for (let tries = 0; tries < 10 && saved && !isApplied(saved); tries++) {
                await sleep(20);
                saved = await read();
            }
            this.setState({ gameConfig: saved ? readGameConfig(saved) : config });
        });
    }
}

export const client = new BuzzerClient();
export const useClient = () => useSyncExternalStore(client.subscribe, client.getState);
