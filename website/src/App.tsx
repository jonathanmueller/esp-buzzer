import { Spinner } from '@nextui-org/react';
import classNames from 'classnames';
import { AnimatePresence, MotionConfig, motion } from 'framer-motion';
import { useState } from 'react';
import { ExclamationTriangleFill } from 'react-bootstrap-icons';
import { useClient } from './BuzzerClient';
import BuzzerCard from './BuzzerCard';
import { useDebugLog } from './DebugLog';
import DebugView from './DebugView';
import TopBar from './TopBar';

/* Behind the other cards, which move at the same time */
const HIDDEN = { opacity: 0, scale: 0.8, zIndex: -1 };
const APPEAR = {
  initial: HIDDEN,
  animate: { opacity: 1, scale: 1, transitionEnd: { zIndex: 0 } },
  exit: HIDDEN,
  transition: { duration: 0.25, zIndex: { duration: 0 } },
};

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
          <main className={classNames("relative isolate mx-auto container flex flex-wrap justify-center gap-5", isLost && "opacity-35")} {...isLost ? { inert: "" } : {}}>
            <MotionConfig reducedMotion="user">
              <AnimatePresence mode="popLayout">
                {buzzers.map(buzzer => <motion.div key={buzzer.mac} layout="position" {...APPEAR}>
                  <BuzzerCard buzzer={buzzer} />
                </motion.div>)}
                {status === "connected" && !buzzers.length && <motion.div key="empty" {...APPEAR}>
                  <Spinner size="lg" color="white" label="Buzzer einschalten" className="rounded-large bg-content1 p-8" />
                </motion.div>}
              </AnimatePresence>
            </MotionConfig>
          </main>
        </div>
      </div>
      {showsDebug && <DebugView height={debugHeight} onResize={setDebugHeight} />}
    </div>
  );
}

export default App;
