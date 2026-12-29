import { Switch } from "@nextui-org/react";
import classNames from "classnames";
import { client, useClient } from "./BuzzerClient";
import ConnectionButton from "./ConnectionButton";
import GameConfigButton from "./GameConfigButton";
import ShutdownAllButton from "./ShutdownAllButton";

const FIELD = "edge-button h-14 px-5 text-small";
const DIVIDED = `${FIELD} border-divider max-md:border-t`;

function TopBar() {
    const { status, buzzers } = useClient();
    const isConnected = status === "connected";
    const playable = buzzers.filter(b => b.playable);
    const activeCount = playable.filter(b => b.active).length;
    const isMixed = activeCount > 0 && activeCount < playable.length;

    const hasActions = isConnected || status === "lost";

    return <header className="flex flex-wrap items-stretch rounded-large bg-content1 shadow-medium">
        <ConnectionButton className={classNames(FIELD, "max-md:w-full md:rounded-l-large", hasActions ? "max-md:rounded-t-large" : "max-md:rounded-large")} />
        <span className="grow max-md:hidden" />
        {hasActions && <>
            <div className={classNames(DIVIDED, "flex items-center justify-center max-md:flex-1 md:border-l")}>
                <Switch
                    size="sm"
                    isSelected={activeCount > 0 && !isMixed}
                    isDisabled={!isConnected || !playable.length}
                    onValueChange={active => client.setAllActive(active)}
                    classNames={isMixed ? { wrapper: "bg-primary-200", thumb: "ml-2" } : undefined}
                ><span className="whitespace-nowrap">Alle aktiv</span></Switch>
            </div>
            <GameConfigButton className={classNames(DIVIDED, "max-md:flex-1 border-l")} isDisabled={!isConnected} />
            <ShutdownAllButton className={classNames(DIVIDED, "max-md:w-full max-md:rounded-b-large md:border-l md:rounded-r-large")} />
        </>}
    </header>;
}

export default TopBar;
