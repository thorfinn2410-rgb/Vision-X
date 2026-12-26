import react from '@vitejs/plugin-react';
import { defineConfig } from 'vitest/config';

// Development: the browser opens http://localhost:8000 (Vite). Vite forwards
// the gateway paths to the Node server on port 8787, so the page talks to a
// single origin and needs no CORS on the ESP32.
const gateway = 'http://127.0.0.1:8787';

export default defineConfig({
  plugins: [react()],
  server: {
    port: 8000,
    strictPort: true,
    proxy: {
      '/gateway': gateway,
      '/ai': gateway,
      '/device': { target: gateway, ws: true },
    },
  },
  build: {
    outDir: 'dist',
    target: 'es2022',
  },
  test: {
    projects: [
      {
        extends: true,
        test: {
          name: 'web',
          environment: 'jsdom',
          include: ['src/**/*.test.{ts,tsx}'],
          setupFiles: ['src/test/setup.ts'],
        },
      },
      {
        test: {
          name: 'server',
          environment: 'node',
          include: ['test/**/*.test.js'],
          setupFiles: ['test/setup.js'],
          testTimeout: 15000,
        },
      },
    ],
  },
});
