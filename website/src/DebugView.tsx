import { Button, Tooltip } from "@nextui-org/react";
import classNames from "classnames";
import { memo, ReactNode, UIEvent, useLayoutEffect, useRef, useState } from "react";
import { ArrowDown, Check2, Clipboard, ExclamationTriangleFill, Trash, XLg } from "react-bootstrap-icons";
import { useClient } from "./BuzzerClient";
import { debugLog, LogLine, useDebugLog } from "./DebugLog";
import Tabs from "./Tabs";

type Device = { mac: string, name: string, color?: string; };

const MIN_HEIGHT = 160;

const isProblem = ({ level }: LogLine) => level === "E" || level === "W";
const clock = (time: number) => `${new Date(time).toLocaleTimeString("de")}.${String(Math.floor(time) % 1000).padStart(3, "0")}`;

/** Buzzers and everyone else who sends a log, which are controllers */
function useDevices(): Device[] {
    const { buzzers } = useClient();
    const { lines, loads } = useDebugLog();
    const others = [...new Set([...Object.keys(loads), ...lines.map(l => l.mac)])].filter(mac => !buzzers.some(b => b.mac === mac)).sort();
    const shortId = (mac: string) => mac.slice(-5).toUpperCase();
    return [
        ...others.map(mac => ({ mac, name: others.length > 1 ? `Controller ${shortId(mac)}` : "Controller" })),
        ...buzzers.filter(b => b.compatible).map(({ mac, color }) => ({ mac, name: shortId(mac), color })),
    ];
}

function DeviceName({ name, color, className }: { name: string, color?: string, className?: string; }) {
    return <span className={classNames("inline-flex items-center gap-2 whitespace-nowrap", className)}>
        <span className="size-2.5 shrink-0 rounded-full ring-1 ring-white/70" style={{ backgroundColor: color }} />
        {name}
    </span>;
}

const Row = memo(function Row({ line, name, color }: { line: LogLine, name: string, color?: string; }) {
    return <div className="flex items-start gap-x-3 max-md:flex-wrap px-4 py-0.5 hover:bg-default-100/60">
        <span className="shrink-0 text-default-500 tabular-nums">{clock(line.time)}</span>
        <DeviceName name={name} color={color} className="min-w-24 shrink-0" />
        <span className={classNames("grow min-w-0 max-md:basis-full break-words", isProblem(line) && "text-red-400", line.level === "gap" && "text-default-500")}>
            {isProblem(line) && <ExclamationTriangleFill className="inline mr-1.5 -mt-0.5" aria-label="Fehler" />}{line.text}
        </span>
        <span className="shrink-0 text-default-400 max-lg:hidden">{line.source}</span>
    </div>;
});

function LogList({ devices, lines, className }: { devices: Device[], lines: LogLine[], className?: string; }) {
    const scroller = useRef<HTMLDivElement>(null);
    const lastScrollTop = useRef(0);
    const [follows, setFollows] = useState(true);

    useLayoutEffect(() => {
        if (follows && scroller.current) scroller.current.scrollTop = scroller.current.scrollHeight;
    });

    const onScroll = ({ currentTarget: e }: UIEvent<HTMLDivElement>) => {
        if (e.scrollHeight - e.scrollTop - e.clientHeight < 8) setFollows(true);
        else if (e.scrollTop < lastScrollTop.current) setFollows(false); // Resizing the window also moves it away from the end, but not up
        lastScrollTop.current = e.scrollTop;
    };

    return <div className={classNames("relative grow min-w-0", className)}>
        <div
            ref={scroller}
            role="log"
            aria-label="Protokoll"
            tabIndex={0}
            className="h-full overflow-y-auto py-2 font-mono text-tiny outline-none focus-visible:ring-2 ring-inset ring-focus"
            onScroll={onScroll}
        >
            {lines.map(line => {
                const device = devices.find(d => d.mac === line.mac);
                return <Row key={line.id} line={line} name={device?.name ?? line.mac} color={device?.color} />;
            })}
        </div>
        {!follows && <Button size="sm" disableRipple radius="full" className="absolute bottom-3 left-1/2 -translate-x-1/2 shadow-medium"
            startContent={<ArrowDown />} onPress={() => setFollows(true)}>Neueste</Button>}
    </div>;
}

function LoadTable({ devices }: { devices: Device[]; }) {
    const { loads } = useDebugLog();
    const isIdle = (task: string) => task.startsWith("IDLE");
    const tasks = [...new Set(devices.flatMap(d => (loads[d.mac] ?? []).map(l => l.task)))].sort((a, b) => Number(isIdle(a)) - Number(isIdle(b)));
    const head = "sticky top-0 z-10 bg-content1 pt-3 pb-1 font-normal text-left text-default-500";

    return <table className="max-md:w-full pr-2 pb-2 text-tiny border-separate border-spacing-0">
        <thead>
            <tr>
                <th scope="col" className={classNames(head, "px-4")}>CPU-Last</th>
                {tasks.map(task => <th key={task} scope="col" className={classNames(head, "px-2")}>{task}</th>)}
            </tr>
        </thead>
        <tbody>
            {devices.map(({ mac, name, color }) => <tr key={mac}>
                <th scope="row" className="h-7 px-4 font-normal text-left"><DeviceName name={name} color={color} /></th>
                {tasks.map(task => {
                    const history = loads[mac]?.find(l => l.task === task)?.history;
                    if (!history) return <td key={task} />;

                    const now = history[history.length - 1];
                    const average = Math.round(history.reduce((a, b) => a + b) / history.length);
                    return <td key={task} className="px-2" title={`Letzte Minute: im Schnitt ${average} %, höchstens ${Math.max(...history)} %`}>
                        <span className="tabular-nums">{now} %</span>
                        <span className="block w-8 lg:w-14 h-1 mt-0.5 rounded-full overflow-hidden bg-default-100">
                            <span className={classNames("block h-full rounded-full transition-[width] duration-500", now > 0 && "min-w-1", isIdle(task) ? "bg-default-400" : "bg-[#3987e5]")} style={{ width: `${now}%` }} />
                        </span>
                    </td>;
                })}
            </tr>)}
        </tbody>
    </table>;
}

function ResizeHandle({ height, onResize }: { height: number, onResize: (height: number) => void; }) {
    const resize = (value: number) => onResize(Math.round(Math.max(MIN_HEIGHT, Math.min(window.innerHeight * 0.8, value))));

    return <div
        role="separator"
        aria-orientation="horizontal"
        aria-label="Höhe"
        aria-valuenow={height}
        tabIndex={0}
        className="group absolute z-20 inset-x-0 -top-1.5 h-3 cursor-row-resize touch-none outline-none"
        onPointerDown={e => e.currentTarget.setPointerCapture(e.pointerId)}
        onPointerMove={e => { if (e.currentTarget.hasPointerCapture(e.pointerId)) resize(window.innerHeight - e.clientY); }}
        onKeyDown={e => {
            if (e.key !== "ArrowUp" && e.key !== "ArrowDown") return;
            e.preventDefault();
            resize(height + (e.key === "ArrowUp" ? 24 : -24));
        }}
    >
        <span className="block h-0.5 mt-1.5 bg-default-200 group-hover:bg-primary group-focus-visible:bg-primary" />
    </div>;
}

function DebugView({ height, onResize }: { height: number, onResize: (height: number) => void; }) {
    const { lines } = useDebugLog();
    const devices = useDevices();
    const [tab, setTab] = useState(0); // Only on small screens, otherwise there is room for both
    const [chosen, setChosen] = useState<string[]>([]); // All devices are shown as long as none is chosen
    const [onlyProblems, setOnlyProblems] = useState(false);
    const [isCopied, setIsCopied] = useState(false);

    const selected = chosen.filter(mac => devices.some(d => d.mac === mac));
    const toggle = (mac: string) => setChosen(selected.includes(mac) ? selected.filter(x => x !== mac) : [...selected, mac]);
    const shown = lines.filter(l => (!selected.length || selected.includes(l.mac)) && (!onlyProblems || isProblem(l)));
    const problems = lines.filter(isProblem).length;

    const onCopy = async () => {
        const name = (mac: string) => devices.find(d => d.mac === mac)?.name ?? mac;
        await navigator.clipboard.writeText(shown.map(l => [clock(l.time), name(l.mac), l.level !== "gap" && `[${l.level}]`, l.text, l.source && `(${l.source})`].filter(Boolean).join(" ")).join("\n"));
        setIsCopied(true);
        setTimeout(() => setIsCopied(false), 1500);
    };

    const chip = (key: string, isOn: boolean, onClick: () => void, content: ReactNode) => <button
        key={key}
        type="button"
        aria-pressed={isOn}
        onClick={onClick}
        className={classNames("h-8 px-3 rounded-small text-small whitespace-nowrap outline-none focus-visible:ring-2 ring-focus inline-flex items-center gap-2", isOn ? "bg-default-200" : "hover:bg-default-200/40")}
    >{content}</button>;

    const action = (label: string, icon: ReactNode, onPress: () => void) => <Tooltip className="dark text-foreground" content={label}>
        <Button isIconOnly size="sm" disableRipple variant="light" aria-label={label} onPress={onPress}>{icon}</Button>
    </Tooltip>;

    const logClass = tab !== 0 && "max-md:hidden";
    const loadClass = tab !== 1 && "max-md:hidden";

    return <section aria-label="Debug" className="relative z-10 shrink-0 max-h-[80dvh] flex flex-col bg-content1 shadow-medium" style={{ height }}>
        <ResizeHandle height={height} onResize={onResize} />
        <header className="flex flex-wrap items-center gap-1 p-2 border-b border-divider">
            <h2 className="px-2 text-medium font-semibold">Debug</h2>
            <div className="w-56 mr-2 md:hidden">
                <Tabs label="Ansicht" options={[{ value: 0, label: "Protokoll" }, { value: 1, label: "CPU-Last" }]} value={tab} onChange={setTab} />
            </div>
            <div className={classNames("contents", logClass)}>
                {devices.map(({ mac, name, color }) => chip(mac, selected.includes(mac), () => toggle(mac), <DeviceName name={name} color={color} />))}
                {chip("problems", onlyProblems, () => setOnlyProblems(!onlyProblems), <>
                    <ExclamationTriangleFill className="text-red-400" />Fehler{problems > 0 && <span className="tabular-nums text-default-500">{problems}</span>}
                </>)}
            </div>
            <span className="grow" />
            <div className={classNames("contents", logClass)}>
                {action("Kopieren", isCopied ? <Check2 /> : <Clipboard />, onCopy)}
                {action("Leeren", <Trash />, () => debugLog.clear())}
            </div>
            {action("Schließen", <XLg />, () => debugLog.setOpen(false))}
        </header>
        <div className="grow min-h-0 flex">
            <LogList devices={devices} lines={shown} className={classNames(logClass)} />
            <div className={classNames("shrink-0 md:max-w-[50%] max-md:w-full overflow-auto [scrollbar-gutter:stable] md:border-l border-divider", loadClass)}>
                <LoadTable devices={devices} />
            </div>
        </div>
    </section>;
}

export default DebugView;
