import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import { App } from './App';
import { AnalysisProvider } from './state/analysis';
import { ConnectionProvider, createDefaultManager } from './state/connection';
import './styles.css';

const manager = createDefaultManager();

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <ConnectionProvider manager={manager}>
      <AnalysisProvider>
        <App />
      </AnalysisProvider>
    </ConnectionProvider>
  </StrictMode>,
);

// Installable app: the service worker caches the page itself (not device data)
// so the website opens without the server and reconnects when it is back.
if (import.meta.env.PROD && 'serviceWorker' in navigator) {
  window.addEventListener('load', () => {
    navigator.serviceWorker.register('/sw.js').catch(() => {
      /* the site works without it */
    });
  });
}
