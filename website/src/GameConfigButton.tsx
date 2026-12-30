import { Button, Popover, PopoverContent, PopoverTrigger, Switch } from "@nextui-org/react";
import { useState } from "react";
import { Sliders } from "react-bootstrap-icons";
import { client, GameConfig, useClient } from "./BuzzerClient";
import DurationInput from "./DurationInput";
import Tabs from "./Tabs";
import { led_effect_t, node_mode_t } from "./util";

const MODES = [
    { value: node_mode_t.MODE_DEFAULT, label: "Standard" },
    { value: node_mode_t.MODE_SIMON_SAYS, label: "Simon Says" },
];

const EFFECTS = [
    { value: led_effect_t.EFFECT_NONE, label: "Keiner" },
    { value: led_effect_t.EFFECT_FLASH_WHITE, label: "Weißer Blitz" },
    { value: led_effect_t.EFFECT_FLASH_BASE_COLOR, label: "Farbiger Blitz" },
];

function GameConfigForm({ gameConfig, onClose }: { gameConfig: GameConfig, onClose: () => void; }) {
    const { status } = useClient();
    const [config, setConfig] = useState(gameConfig);
    const [isSaving, setIsSaving] = useState(false);
    const update = (change: Partial<GameConfig>) => setConfig(previous => ({ ...previous, ...change }));

    const isChanged = (Object.keys(config) as (keyof GameConfig)[]).some(key => config[key] !== gameConfig[key]);

    const onSave = async () => {
        setIsSaving(true);
        const saved = await client.setGameConfig(config);
        setIsSaving(false);
        if (saved) onClose();
    };

    return <div className="flex flex-col gap-3 w-full text-small">
        <div className="flex flex-col gap-2">
            <span className="px-2">Modus</span>
            <Tabs label="Modus" options={MODES} value={config.mode} onChange={v => update({ mode: v })} />
        </div>
        {config.mode === node_mode_t.MODE_DEFAULT && <>
            <DurationInput label="Buzzer aktiv" value={config.buzzer_active_time} onChange={v => update({ buzzer_active_time: v })} />
            <DurationInput label="Buzzer deaktiviert" zeroLabel="Nein" value={config.deactivation_time_after_buzzing} onChange={v => update({ deactivation_time_after_buzzing: v })} />
            <div className="flex flex-col gap-2">
                <span className="px-2">Buzzer-Effekt</span>
                <Tabs label="Buzzer-Effekt" options={EFFECTS} value={config.buzz_effect} onChange={v => update({ buzz_effect: v })} />
            </div>
            <div className="flex flex-col items-start gap-3 px-2 py-1">
                <Switch size="sm" isSelected={config.can_buzz_while_other_is_active} onValueChange={v => update({ can_buzz_while_other_is_active: v })}>Gleichzeitiges Drücken erlaubt</Switch>
                <Switch size="sm" isSelected={config.must_release_before_pressing} onValueChange={v => update({ must_release_before_pressing: v })}>Loslassen vor Drücken erforderlich</Switch>
            </div>
        </>}
        <div className="grid grid-cols-2 gap-2">
            <Button disableRipple onPress={onClose}>Abbrechen</Button>
            <Button disableRipple color="primary" isDisabled={!isChanged || status !== "connected"} isLoading={isSaving} onPress={onSave}>Speichern</Button>
        </div>
    </div>;
}

function GameConfigButton({ className, isDisabled }: { className?: string, isDisabled?: boolean; }) {
    const { gameConfig } = useClient();
    const [isOpen, setIsOpen] = useState(false);

    if (isOpen && !gameConfig) setIsOpen(false); // Disconnected

    return <Popover className="dark text-foreground" placement="bottom" isOpen={isOpen} onOpenChange={setIsOpen}>
        <PopoverTrigger>
            <Button disableRipple variant="light" radius="none" className={className} isDisabled={isDisabled} startContent={<Sliders />}>Spielkonfiguration</Button>
        </PopoverTrigger>
        <PopoverContent className="popup w-96 max-w-[calc(100vw-1.5rem)]">
            {gameConfig && <GameConfigForm gameConfig={gameConfig} onClose={() => setIsOpen(false)} />}
        </PopoverContent>
    </Popover>;
}

export default GameConfigButton;
