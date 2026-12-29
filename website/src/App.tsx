import { Spinner } from '@nextui-org/react';
import classNames from 'classnames';
import { useState } from 'react';
import { ExclamationTriangleFill } from 'react-bootstrap-icons';
import { useClient } from './BuzzerClient';
import BuzzerCard from './BuzzerCard';
import { useDebugLog } from './DebugLog';
import DebugView from './DebugView';
import TopBar from './TopBar';

const isSupported = !!navigator.usb || !!navigator.bluetooth;

function App() {
  const { status, error, buzzers } = useClient();
  const { isOpen } = useDebugLog();
  const [debugHeight, setDebugHeight] = useState(340);
  const message = isSupported ? error : "In Chrome oder Edge öffnen";
  const isLost = status === "lost";
  const showsDebug = isOpen && (status === "connected" || isLost);

  return (
    <div className="flex flex-col h-dvh dark:bg-gray-800">
      <div className="grow min-h-0 overflow-y-auto">
        {/* Too high on small screens to keep it visible */}
        <div className="md:sticky top-0 z-10 px-3 md:px-5 pt-3 md:pt-5 pb-5 dark:bg-gray-800">
          <div className="mx-auto container">{isSupported && <TopBar />}</div>
        </div>

        <div className="px-3 md:px-5 pb-5">
          <div role="alert" className="flex items-center justify-center gap-2 min-h-6 mb-5 text-red-400 font-bold text-center">
            {message && <><ExclamationTriangleFill className="shrink-0" />{message}</>}
          </div>

          {/* React 18 only passes unknown attributes on as strings */}
          <main className={classNames("mx-auto container flex flex-wrap justify-center gap-5", isLost && "opacity-35")} {...isLost ? { inert: "" } : {}}>
            {buzzers.map(buzzer => <BuzzerCard key={buzzer.mac} buzzer={buzzer} />)}
            {status === "connected" && !buzzers.length && <Spinner size="lg" color="white" label="Buzzer einschalten" className="rounded-large bg-content1 p-8" />}
          </main>
        </div>
      </div>
      {showsDebug && <DebugView height={debugHeight} onResize={setDebugHeight} />}
    </div>
  );
}

export default App;
