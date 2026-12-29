import { Button, Popover, PopoverContent, PopoverTrigger } from "@nextui-org/react";
import classNames from "classnames";
import { useState } from "react";
import { Power } from "react-bootstrap-icons";
import { client, useClient } from "./BuzzerClient";

function ShutdownAllButton({ className }: { className?: string; }) {
    const { status, buzzers } = useClient();
    const [isOpen, setIsOpen] = useState(false);

    const onConfirm = () => {
        setIsOpen(false);
        client.shutdownAll();
    };

    return <Popover className="dark text-foreground" placement="bottom-end" isOpen={isOpen} onOpenChange={setIsOpen}>
        <PopoverTrigger>
            <Button disableRipple variant="light" color="danger" radius="none" className={classNames(className, "aria-expanded:!bg-danger/20")}
                isDisabled={status !== "connected" || !buzzers.length} startContent={<Power />}>Alle ausschalten</Button>
        </PopoverTrigger>
        <PopoverContent className="popup items-stretch gap-3 min-w-64">
            <span className="px-2 pt-2 text-medium">{buzzers.length === 1 ? "1 Buzzer" : `Alle ${buzzers.length} Buzzer`} ausschalten?</span>
            <div className="grid grid-cols-2 gap-2">
                <Button disableRipple onPress={() => setIsOpen(false)}>Abbrechen</Button>
                <Button disableRipple color="danger" onPress={onConfirm}>Ausschalten</Button>
            </div>
        </PopoverContent>
    </Popover>;
}

export default ShutdownAllButton;
