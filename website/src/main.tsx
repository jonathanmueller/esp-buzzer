import { NextUIProvider } from "@nextui-org/react";
import { Buffer } from 'buffer';

import React from 'react';
import ReactDOM from 'react-dom/client';
import App from "./App.tsx";
import { client } from "./BuzzerClient";
import './index.css';

// eslint-disable-next-line @typescript-eslint/ban-ts-comment
// @ts-ignore
window.Buffer = Buffer;

client.start();

ReactDOM.createRoot(document.getElementById('root')!).render(
  <React.StrictMode>
    <NextUIProvider>
      <main className="dark text-foreground bg-background">
        <App />
      </main>
    </NextUIProvider>
  </React.StrictMode>,
);
