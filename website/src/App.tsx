import { Spinner } from '@nextui-org/react';
import classNames from 'classnames';
import { ExclamationTriangleFill } from 'react-bootstrap-icons';
import { useClient } from './BuzzerClient';
import BuzzerCard from './BuzzerCard';
import TopBar from './TopBar';

const isSupported = !!navigator.usb || !!navigator.bluetooth;

function App() {
  const { status, error, buzzers } = useClient();
  const message = isSupported ? error : "In Chrome oder Edge öffnen";
  const isLost = status === "lost";

  return (
    <div className="dark:bg-gray-800 px-3 md:px-5">
      <div className="mx-auto pt-3 md:pt-10 pb-10 container flex flex-col min-h-screen">
        {isSupported && <TopBar />}

        <div role="alert" className="flex items-center justify-center gap-2 min-h-6 my-5 text-red-400 font-bold text-center">
          {message && <><ExclamationTriangleFill className="shrink-0" />{message}</>}
        </div>

        {/* React 18 only passes unknown attributes on as strings */}
        <main className={classNames("flex flex-wrap justify-center gap-5", isLost && "opacity-35")} {...isLost ? { inert: "" } : {}}>
          {buzzers.map(buzzer => <BuzzerCard key={buzzer.mac} buzzer={buzzer} />)}
          {status === "connected" && !buzzers.length && <Spinner size="lg" color="white" label="Buzzer einschalten" className="rounded-large bg-content1 p-8" />}
        </main>
      </div>
    </div>
  );
}

export default App;
