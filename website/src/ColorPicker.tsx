import classNames from "classnames";
import { useEffect, useRef } from "react";

const PRESETS: { [color: string]: string; } = {
    "#ff0000": "Rot", "#ff6a00": "Orange", "#ffd000": "Gelb", "#00a000": "Grün",
    "#00a0a0": "Türkis", "#0030ff": "Blau", "#a000c0": "Lila", "#ffffff": "Weiß",
};
const SWATCH = "size-[30px] rounded-full cursor-pointer transition-transform hover:scale-110 outline-none focus-visible:ring-2 ring-focus";
const SELECTED = "ring-2 !ring-white ring-offset-2 ring-offset-content1";

function ColorPicker({ color, onChange }: { color: string, onChange: (color: string) => void; }) {
    const input = useRef<HTMLInputElement>(null);
    const latestOnChange = useRef(onChange);
    latestOnChange.current = onChange;

    /* React's onChange fires on every mouse move in the picker, but each change is written to the buzzer's flash */
    useEffect(() => {
        const element = input.current!;
        const listener = () => latestOnChange.current(element.value);
        element.addEventListener("change", listener);
        return () => element.removeEventListener("change", listener);
    }, []);
    useEffect(() => {
        if (document.activeElement !== input.current) input.current!.value = color;
    }, [color]);

    return <div className="flex flex-wrap gap-2">
        {Object.entries(PRESETS).map(([preset, name]) => <button
            key={preset}
            type="button"
            title={name}
            aria-label={name}
            aria-pressed={preset === color}
            onClick={() => onChange(preset)}
            className={classNames(SWATCH, preset === color && SELECTED)}
            style={{ backgroundColor: preset }}
        />)}
        <input ref={input} type="color" title="Andere Farbe" aria-label="Andere Farbe"
            className={classNames(SWATCH, "color-input", !(color in PRESETS) && SELECTED)} />
    </div>;
}

export default ColorPicker;
