// `npm run dev`: the gateway on port 8787 and Vite on port 8000. Vite
// forwards /gateway, /device and /ai to the gateway, so the browser sees one
// origin (http://localhost:8000).

import { spawn } from 'node:child_process';

const children = [
  spawn(process.execPath, ['--watch', 'server/index.js'], {
    stdio: 'inherit',
    env: { ...process.env, VISIONX_DEV: '1', GATEWAY_PORT: '8787' },
  }),
  spawn(process.execPath, ['node_modules/vite/bin/vite.js'], { stdio: 'inherit', env: process.env }),
];

function stop() {
  for (const child of children) child.kill('SIGTERM');
}
for (const child of children) child.on('exit', (code) => {
  stop();
  process.exitCode = code ?? 0;
});
process.on('SIGINT', stop);
process.on('SIGTERM', stop);
