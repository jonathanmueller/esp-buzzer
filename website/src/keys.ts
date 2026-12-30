import { key_config_t, key_modifier_t } from "./util";

type Key = Pick<key_config_t, "modifiers" | "scan_code">;

const NAMED: { [code: string]: [scan_code: number, label: string]; } = {
    Enter: [0x28, "Enter"], Escape: [0x29, "Esc"], Backspace: [0x2A, "Rücktaste"], Tab: [0x2B, "Tab"], Space: [0x2C, "Leertaste"],
    PrintScreen: [0x46, "Druck"], ScrollLock: [0x47, "Rollen"], Pause: [0x48, "Pause"], Insert: [0x49, "Einfg"],
    Home: [0x4A, "Pos1"], PageUp: [0x4B, "Bild hoch"], Delete: [0x4C, "Entf"], End: [0x4D, "Ende"], PageDown: [0x4E, "Bild runter"],
    ArrowRight: [0x4F, "Pfeil rechts"], ArrowLeft: [0x50, "Pfeil links"], ArrowDown: [0x51, "Pfeil runter"], ArrowUp: [0x52, "Pfeil hoch"],
    NumpadDivide: [0x54, "Num /"], NumpadMultiply: [0x55, "Num *"], NumpadSubtract: [0x56, "Num -"], NumpadAdd: [0x57, "Num +"],
    NumpadEnter: [0x58, "Num Enter"], NumpadDecimal: [0x63, "Num ,"],
};

/* Labels of a German keyboard, if the browser does not know the layout */
const PRINTED: { [code: string]: [scan_code: number, label: string]; } = {
    Minus: [0x2D, "ß"], Equal: [0x2E, "´"], BracketLeft: [0x2F, "Ü"], BracketRight: [0x30, "+"], Backslash: [0x31, "#"],
    Semicolon: [0x33, "Ö"], Quote: [0x34, "Ä"], Backquote: [0x35, "^"], Comma: [0x36, ","], Period: [0x37, "."], Slash: [0x38, "-"],
    IntlBackslash: [0x64, "<"],
};

/* What is printed on the user's keyboard, e.g. Y and Z on QWERTZ */
let layout: Map<string, string> | undefined;
(navigator as { keyboard?: { getLayoutMap?: () => Promise<Map<string, string>>; }; }).keyboard?.getLayoutMap?.().then(map => { layout = map; }).catch(() => { });

/* HID scan codes name the position of a key, like e.code. e.key depends on the layout. */
function scanCode(code: string): number {
    if (/^Key[A-Z]$/.test(code)) return 0x04 + code.charCodeAt(3) - "A".charCodeAt(0);
    if (/^(Digit|Numpad)\d$/.test(code)) return 0x1E + (Number(code.slice(-1)) + 9) % 10;
    if (/^F([1-9]|1[0-2])$/.test(code)) return 0x39 + Number(code.slice(1));
    return (NAMED[code] ?? PRINTED[code])?.[0] ?? 0;
}

/** undefined for keys that can not be assigned, e.g. Shift on its own */
export function keyFromEvent(e: KeyboardEvent): Key | undefined {
    const scan_code = scanCode(e.code);
    if (!scan_code) return undefined;
    return {
        scan_code,
        modifiers: (e.ctrlKey ? key_modifier_t.LEFT_CTRL : 0) | (e.altKey ? key_modifier_t.LEFT_ALT : 0)
            | (e.shiftKey ? key_modifier_t.LEFT_SHIFT : 0) | (e.metaKey ? key_modifier_t.LEFT_GUI : 0),
    };
}

function printedLabel(code: string, fallback: string): string {
    const label = layout?.get(code) ?? fallback;
    const upperCase = label.toUpperCase();
    return upperCase.length === label.length ? upperCase : label; // ß would become SS
}

function charLabel(scan_code: number): string {
    if (scan_code >= 0x04 && scan_code <= 0x1D) {
        const char = String.fromCharCode("A".charCodeAt(0) + scan_code - 0x04);
        return printedLabel(`Key${char}`, char);
    }
    const printed = Object.entries(PRINTED).find(([, [code]]) => code === scan_code);
    if (printed) return printedLabel(printed[0], printed[1][1]);
    if (scan_code >= 0x1E && scan_code <= 0x27) return String((scan_code - 0x1D) % 10);
    if (scan_code >= 0x3A && scan_code <= 0x45) return `F${scan_code - 0x39}`;
    return Object.values(NAMED).find(([code]) => code === scan_code)?.[1] ?? `0x${scan_code.toString(16)}`;
}

export function keyLabel({ modifiers, scan_code }: Key): string {
    if (!scan_code) return "Keine Taste";
    return [
        modifiers & key_modifier_t.ALL_CTRL && "Strg",
        modifiers & key_modifier_t.ALL_ALT && "Alt",
        modifiers & key_modifier_t.ALL_SHIFT && "Umschalt",
        modifiers & key_modifier_t.ALL_GUI && "Win",
        charLabel(scan_code),
    ].filter(Boolean).join(" + ");
}
