import { useEffect, useRef, useState } from "react";

/* Steps grow with the value */
const STEPS = [0, 500, 1000, 1500, 2000, 2500, 3000, 3500, 4000, 4500, 5000, 6000, 7000, 8000, 9000, 10000, 12000, 15000, 20000, 25000, 30000, 40000, 50000, 60000];
const MAX_MS = 65000; // Stored as 16 bit
const HOLD_DELAY_MS = 400;
const HOLD_REPEAT_MS = 110;

type DurationInputProps = {
    label: string,
    value: number, // [ms]
    onChange: (value: number) => void,
    zeroLabel?: string;
};

const format = (ms: number) => (ms / 1000).toLocaleString("de", { maximumFractionDigits: 1 });

function parse(text: string): number | undefined {
    const seconds = parseFloat(text.replace(",", "."));
    return Number.isFinite(seconds) ? Math.min(MAX_MS, Math.max(0, Math.round(seconds * 10) * 100)) : undefined;
}

function DurationInput({ label, value, onChange, zeroLabel = "0 s" }: DurationInputProps) {
    const [text, setText] = useState<string>(); // Only set while typing
    const timer = useRef<number>();
    const current = useRef(value);
    current.current = value;

    const set = (next: number) => {
        current.current = next;
        onChange(next);
    };
    const latestSet = useRef(set);
    latestSet.current = set; // Holding a button outlives several renders

    const step = (direction: 1 | -1) => {
        const next = direction > 0 ? STEPS.find(s => s > current.current) : [...STEPS].reverse().find(s => s < current.current);
        if (next !== undefined) latestSet.current(next);
        return current.current;
    };
    const commit = () => {
        const next = text === undefined ? undefined : parse(text);
        if (next !== undefined && next !== value) set(next);
    };

    const release = () => clearTimeout(timer.current);
    useEffect(() => release, []);
    const hold = (direction: 1 | -1) => {
        const repeat = () => { step(direction); timer.current = window.setTimeout(repeat, HOLD_REPEAT_MS); };
        step(direction);
        timer.current = window.setTimeout(repeat, HOLD_DELAY_MS);
    };

    const button = (direction: 1 | -1, isDisabled: boolean) => <button
        type="button"
        aria-label={`${label} ${direction > 0 ? "länger" : "kürzer"}`}
        disabled={isDisabled}
        onPointerDown={e => { if (e.button === 0) hold(direction); }}
        onPointerUp={release}
        onPointerLeave={release}
        onPointerCancel={release}
        onClick={e => { if (e.detail === 0) step(direction); /* Keyboard */ }}
        className="size-9 rounded-small bg-default-200 hover:bg-default-300 text-large leading-none select-none touch-manipulation outline-none focus-visible:ring-2 ring-focus disabled:opacity-disabled disabled:hover:bg-default-200"
    >{direction > 0 ? "+" : "−"}</button>;

    return <div className="flex items-center justify-between gap-4">
        <span className="pl-2">{label}</span>
        <div className="flex rounded-medium bg-content2 p-1">
            {button(-1, value <= STEPS[0])}
            <input
                inputMode="decimal"
                aria-label={`${label} in Sekunden`}
                value={text ?? (value === 0 ? zeroLabel : `${format(value)} s`)}
                onFocus={e => { setText(format(value)); const input = e.target; requestAnimationFrame(() => input.select()); }}
                onChange={e => setText(e.target.value)}
                onBlur={() => { commit(); setText(undefined); }}
                onKeyDown={e => {
                    if (e.key === "ArrowUp" || e.key === "ArrowDown") {
                        e.preventDefault();
                        commit();
                        setText(format(step(e.key === "ArrowUp" ? 1 : -1)));
                    } else if (e.key === "Enter") {
                        e.preventDefault();
                        e.currentTarget.blur();
                    }
                }}
                className="w-[4.5rem] bg-transparent text-center font-semibold rounded-small outline-none focus-visible:ring-2 ring-focus"
            />
            {button(1, value >= STEPS[STEPS.length - 1])}
        </div>
    </div>;
}

export default DurationInput;
