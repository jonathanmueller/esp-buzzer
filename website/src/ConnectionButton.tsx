import { Button, Popover, PopoverContent, PopoverTrigger } from "@nextui-org/react";
import classNames from "classnames";
import { useState } from "react";
import { Check2, ChevronDown } from "react-bootstrap-icons";
import { client, Status, useClient } from "./BuzzerClient";
import { debugLog, useDebugLog } from "./DebugLog";

const DOT: Record<Status, string> = {
    off: "bg-default-400",
    connecting: "bg-yellow-300 animate-pulse",
    connected: "bg-green-500",
    lost: "bg-red-400",
};

function ConnectionButton({ className }: { className?: string; }) {
    const { status, type } = useClient();
    const { isOpen: isDebugOpen } = useDebugLog();
    const [isOpen, setIsOpen] = useState(false);

    const label: Record<Status, string> = {
        off: "Controller verbinden",
        connecting: "Verbinde …",
        connected: `Über ${type === "usb" ? "USB" : "Bluetooth"} verbunden`,
        lost: "Verbindung unterbrochen",
    };

    const item = (text: string, action: () => void, isDisabled = false, isChecked = false) => <Button disableRipple
        variant="light"
        className="w-full justify-start"
        isDisabled={isDisabled}
        endContent={isChecked && <Check2 className="ml-auto" />}
        onPress={() => { setIsOpen(false); action(); }}
    >{text}</Button>;

    return <Popover className="dark text-foreground" placement="bottom-start" isOpen={isOpen} onOpenChange={setIsOpen}>
        <PopoverTrigger>
            <Button disableRipple variant="light" radius="none" className={className}
                startContent={<span className={classNames("size-2.5 rounded-full shrink-0", DOT[status])} />}
                endContent={<ChevronDown size={12} />}
            >{label[status]}</Button>
        </PopoverTrigger>
        <PopoverContent className="popup min-w-52">
            {status === "off"
                ? <>
                    {item("Über USB", () => client.open("usb"), !navigator.usb)}
                    {item("Über Bluetooth", () => client.open("bluetooth"), !navigator.bluetooth)}
                </>
                : <>
                    {status !== "connecting" && item("Debug", () => debugLog.setOpen(!isDebugOpen), false, isDebugOpen)}
                    {item("Trennen", () => client.disconnect())}
                </>}
        </PopoverContent>
    </Popover>;
}

export default ConnectionButton;
