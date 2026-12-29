import classNames from "classnames";

type TabsProps<T> = {
    label: string,
    options: { value: T, label: string; }[],
    value: T,
    onChange: (value: T) => void,
    isDisabled?: boolean;
};

function Tabs<T extends number>({ label, options, value, onChange, isDisabled }: TabsProps<T>) {
    return <div role="group" aria-label={label} className="flex gap-1 rounded-medium bg-content2 p-1">
        {options.map(option => <button
            key={option.value}
            type="button"
            disabled={isDisabled}
            aria-pressed={option.value === value}
            onClick={() => onChange(option.value)}
            className={classNames("flex-1 h-8 px-2 rounded-small text-small whitespace-nowrap outline-none focus-visible:ring-2 ring-focus disabled:opacity-disabled",
                option.value === value ? "bg-default-200" : "hover:bg-default-200/40")}
        >{option.label}</button>)}
    </div>;
}

export default Tabs;
