import { Button, Switch, Tooltip } from "@nextui-org/react";
import classNames from "classnames";
import { useState } from "react";
import { Power, Reception0, Reception1, Reception2, Reception3, Reception4 } from "react-bootstrap-icons";
import { Buzzer, client } from "./BuzzerClient";
import ColorPicker from "./ColorPicker";
import KeyPicker from "./KeyPicker";
import Tabs from "./Tabs";
import { keyLabel } from "./keys";
import { node_mode_t } from "./util";

const MODES = [
    { value: node_mode_t.MODE_DEFAULT, label: "Standard" },
    { value: node_mode_t.MODE_SIMON_SAYS, label: "Simon Says" },
];

function SignalIcon({ rssi }: { rssi: number; }) {
    if (rssi === 0) return <Reception0 />;
    if (rssi > -60) return <Reception4 className="text-green-600" />;
    if (rssi > -70) return <Reception3 className="text-green-600" />;
    if (rssi > -80) return <Reception2 className="text-yellow-300" />;
    return <Reception1 className="text-red-400" />;
}

function BatteryIcon({ battery }: { battery: number; }) {
    const color = battery > 40 ? "text-green-600" : battery > 20 ? "text-yellow-300" : "text-red-400";

    return <svg xmlns="http://www.w3.org/2000/svg" width="18" height="18" fill="currentColor" className={color} viewBox="0 0 16 16" aria-hidden="true">
        <path d={`M2 6h${Math.min(battery, 100) / 10}v4H2z`} />
        <path d="M2 4a2 2 0 0 0-2 2v4a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2V6a2 2 0 0 0-2-2zm10 1a1 1 0 0 1 1 1v4a1 1 0 0 1-1 1H2a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1zm4 3a1.5 1.5 0 0 1-1.5 1.5v-3A1.5 1.5 0 0 1 16 8" />
    </svg>;
}

/** Black or white, whichever is easier to read on the given color */
function inkColor(color: string) {
    const [r, g, b] = [1, 3, 5].map(i => (parseInt(color.slice(i, i + 2), 16) / 255) ** 2.2);
    return 0.2126 * r + 0.7152 * g + 0.0722 * b > 0.18 ? "#000" : "#fff";
}

function BuzzerCard({ buzzer }: { buzzer: Buzzer; }) {
    const { mac, color, battery, rssi, playable, active, blocked, buzzing, compatible, silent } = buzzer;
    const [isOpen, setIsOpen] = useState(false);

    const shortId = mac.slice(-5).toUpperCase();
    const problem = !compatible ? "Falsche Firmware" : silent ? "Kein Signal" : undefined;

    const onShutdown = () => {
        client.shutdown(mac);
        setIsOpen(false);
    };

    const onBuzz = () => {
        // The controller types the buzzer's key into this page. Enter or Space would press the focused button again.
        (document.activeElement as HTMLElement | null)?.blur();
        client.buzz(mac);
    };

    return <article className={classNames("w-60 h-[24.5rem] flex flex-col rounded-large bg-content1 shadow-medium transition", buzzing && "ring-4 ring-white")}>
        <div className="flex items-center gap-3 px-3 h-12 border-b border-divider text-tiny">
            <Tooltip className="dark text-foreground" content={`MAC ${mac}`}>
                <span className={problem ? "text-red-400" : "text-default-500"}>{problem ?? shortId}</span>
            </Tooltip>
            <span className="grow" />
            <Tooltip className="dark text-foreground" content={rssi === 0 ? "-" : `${rssi} dBm`}><span><SignalIcon rssi={rssi} /></span></Tooltip>
            {compatible && <Tooltip className="dark text-foreground" content={`${buzzer.voltage.toFixed(2)} V`}>
                <span className="flex items-center gap-1.5"><BatteryIcon battery={battery} />{battery} %</span>
            </Tooltip>}
        </div>

        {isOpen
            ? <div className="grow flex flex-col justify-center gap-4 px-4 text-small">
                <div className="flex flex-col gap-2">
                    <span className="text-default-500">Farbe</span>
                    <ColorPicker color={color} onChange={c => client.setColor(mac, c)} />
                </div>
                <div className="flex flex-col gap-2">
                    <span className="text-default-500">Taste</span>
                    <KeyPicker buzzer={buzzer} />
                </div>
                <div className="flex flex-col gap-2">
                    <span className="text-default-500">Modus</span>
                    <Tabs label="Modus" options={MODES} value={buzzer.mode} isDisabled={!compatible} onChange={mode => client.setMode(mac, mode)} />
                </div>
            </div>
            : <div className="grow grid place-items-center">
                <button
                    type="button"
                    title="Auslösen"
                    disabled={!playable}
                    onClick={onBuzz}
                    className={classNames("size-40 p-3 grid place-items-center rounded-full ring-2 ring-white shadow-md shadow-black text-center text-2xl leading-tight font-semibold break-words transition outline-none focus-visible:ring-4 enabled:hover:scale-105 enabled:active:scale-100", blocked && "opacity-40")}
                    style={{ backgroundColor: compatible ? color : "gray", color: inkColor(color) }}
                >{compatible && keyLabel(buzzer.key)}</button>
            </div>}

        <div className="grid grid-cols-2 h-12 border-t border-divider">
            <div className="flex items-center justify-center border-r border-divider">
                {isOpen
                    ? <Button disableRipple variant="light" color="danger" radius="none" className="edge-button w-full h-full px-2 rounded-bl-large" startContent={<Power />} onPress={onShutdown}>Ausschalten</Button>
                    : <Switch size="sm" isSelected={active} isDisabled={!playable} onValueChange={a => client.setActive(mac, a)}>Aktiv</Switch>}
            </div>
            <Button disableRipple variant="light" radius="none" className="edge-button h-full rounded-br-large" isDisabled={!compatible} onPress={() => setIsOpen(!isOpen)}>
                {isOpen ? "Fertig" : "Einstellen"}
            </Button>
        </div>
    </article>;
}

export default BuzzerCard;
