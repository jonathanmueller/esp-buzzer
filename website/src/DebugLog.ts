import type { Buffer } from "buffer";
import { useSyncExternalStore } from "react";
import { debug_log_entry_t } from "./util";

const KEEP_LINES = 1000;
const KEEP_LOADS = 30; // One minute
const STORAGE_KEY = "debug";

/* gap: lines are missing here */
export type LogLevel = "D" | "I" | "W" | "E" | "gap";
export type LogLine = { id: number, time: number, mac: string, level: LogLevel, text: string, source: string; };
/** In percent of one CPU core */
export type TaskLoad = { task: string, history: number[]; };
export type DebugLogState = {
    isOpen: boolean,
    /** Sorted by time */
    lines: LogLine[],
    loads: Record<string, TaskLoad[]>,
};

const hex = (bytes: Iterable<number>) => Array.from(bytes, x => x.toString(16).padStart(2, "0")).join(":");

class DebugLog {
    /* Stays open after a reload, but not in a new tab */
    private state: DebugLogState = { isOpen: sessionStorage.getItem(STORAGE_KEY) === "1", lines: [], loads: {} };
    private listeners = new Set<() => void>();
    private lastEntries = new Map<string, { sequence: number, time: number; }>();
    private nextId = 0;

    subscribe = (listener: () => void) => {
        this.listeners.add(listener);
        return () => { this.listeners.delete(listener); };
    };
    getState = () => this.state;

    private setState(change: Partial<DebugLogState>) {
        this.state = { ...this.state, ...change };
        this.listeners.forEach(listener => listener());
    }

    setOpen(isOpen: boolean) {
        sessionStorage.setItem(STORAGE_KEY, isOpen ? "1" : "0");
        this.reset();
        this.setState({ isOpen });
    }

    clear() {
        this.setState({ lines: [] });
    }

    /** For another device or after a break */
    reset() {
        this.lastEntries.clear();
        this.setState({ lines: [], loads: {} });
    }

    /** Returns whether the device has more */
    addChunk(chunk: Buffer): boolean {
        const now = Date.now();
        const lines: LogLine[] = [];
        for (let offset = 1; offset + debug_log_entry_t.baseSize <= chunk.length;) {
            const entry = new debug_log_entry_t(chunk.subarray(offset, offset + debug_log_entry_t.baseSize), true);
            offset += debug_log_entry_t.baseSize;
            this.addEntry(entry, chunk.toString("utf8", offset, offset + entry.text_len), now - entry.age_ms, lines);
            offset += entry.text_len;
        }
        if (lines.length) this.setState({ lines: [...this.state.lines, ...lines].sort((a, b) => a.time - b.time || a.id - b.id).slice(-KEEP_LINES) });
        return chunk.length > 0 && chunk[0] !== 0;
    }

    private addEntry(entry: debug_log_entry_t, text: string, receivedAt: number, lines: LogLine[]) {
        const mac = hex(entry.mac_addr);
        const add = (line: Omit<LogLine, "id" | "mac">) => lines.push({ id: this.nextId++, mac, ...line });

        const last = this.lastEntries.get(mac);
        const hasRestarted = last && entry.time < last.time;
        if (last && !hasRestarted && entry.sequence !== (last.sequence + 1) % 256) {
            add({ time: receivedAt - (entry.time - last.time), level: "gap", text: "Zeilen fehlen", source: "" });
        }
        this.lastEntries.set(mac, { sequence: entry.sequence, time: entry.time });

        for (const line of text.split("\n")) {
            if (!line) continue;
            const skipped = /^\.\.\. (\d+) lines skipped/.exec(line);
            /* [  1234][D][file.cpp:56] function(): text */
            const parts = /^\[ *(\d+)\]\[([A-Z])\]\[([^\]]+)\] (?:\S+\(\): )?(.*)$/.exec(line);
            const previous = lines[lines.length - 1];
            if (skipped) {
                add({ time: previous?.mac === mac ? previous.time : receivedAt, level: "gap", text: `${skipped[1]} Zeilen fehlen`, source: "" });
            } else if (parts) {
                const [, time, level, source, message] = parts;
                if (message.startsWith("CPU load: ")) this.addLoads(mac, message);
                else add({ time: receivedAt - (entry.time - Number(time)), level: level as LogLevel, text: message, source });
            } else if (previous?.mac === mac) {
                previous.text += line; // Too long for one packet
            } else {
                add({ time: receivedAt, level: "I", text: line, source: "" });
            }
        }
    }

    /* CPU load: loopTask 85 %, led_loop 13 % */
    private addLoads(mac: string, message: string) {
        const now = new Map(Array.from(message.matchAll(/([^\s,:]+) (\d+) %/g), ([, task, load]) => [task, Number(load)]));
        const known = this.state.loads[mac] ?? [];
        /* The device leaves out tasks below 1 % */
        const loads = known.map(({ task, history }) => ({ task, history: [...history, now.get(task) ?? 0].slice(-KEEP_LOADS) }));
        const added = Array.from(now).filter(([task]) => !known.some(k => k.task === task)).sort((a, b) => b[1] - a[1]);
        this.setState({ loads: { ...this.state.loads, [mac]: [...loads, ...added.map(([task, load]) => ({ task, history: [load] }))] } });
    }
}

export const debugLog = new DebugLog();
export const useDebugLog = () => useSyncExternalStore(debugLog.subscribe, debugLog.getState);
