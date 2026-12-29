import classNames from "classnames";
import { useEffect, useRef, useState } from "react";
import { Buzzer, client } from "./BuzzerClient";
import { keyFromEvent, keyLabel } from "./keys";

function KeyPicker({ buzzer }: { buzzer: Buzzer; }) {
    const { mac } = buzzer;
    const button = useRef<HTMLButtonElement>(null);
    const [isCapturing, setIsCapturing] = useState(false);

    useEffect(() => {
        if (!isCapturing) return;

        const onKeyDown = (e: KeyboardEvent) => {
            e.preventDefault();
            e.stopImmediatePropagation();
            const key = keyFromEvent(e);
            if (!key) return;
            client.setKey(mac, key);
            setIsCapturing(false);
        };
        const onPointerDown = (e: PointerEvent) => {
            if (!button.current?.contains(e.target as Node)) setIsCapturing(false);
        };
        window.addEventListener("keydown", onKeyDown, true);
        window.addEventListener("pointerdown", onPointerDown, true);
        return () => {
            window.removeEventListener("keydown", onKeyDown, true);
            window.removeEventListener("pointerdown", onPointerDown, true);
        };
    }, [isCapturing, mac]);

    return <button
        ref={button}
        type="button"
        title="Taste ändern"
        disabled={!buzzer.compatible}
        onClick={() => setIsCapturing(!isCapturing)}
        className={classNames("min-h-10 px-3 rounded-small border-2 outline-none focus-visible:ring-2 ring-focus disabled:opacity-disabled",
            isCapturing ? "border-white" : "border-default-300 hover:border-default-500 font-semibold")}
    >{isCapturing ? "Taste drücken …" : keyLabel(buzzer.key)}</button>;
}

export default KeyPicker;
