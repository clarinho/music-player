import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { testBridge } from './scripts/test-bridge.ts';
import pkg from './package.json' with { type: 'json' };
export default defineConfig(({ mode }) => ({
  plugins: [svelte(), ...(mode === 'e2e' ? [testBridge()] : [])],
  clearScreen: false,
  // The running version, and the GitHub "owner/repo" whose releases are checked for updates (empty: skip).
  define: { __APP_VERSION__: JSON.stringify(pkg.version), __UPDATE_REPOSITORY__: JSON.stringify(mode === 'e2e' ? 'fixture/localmusic' : process.env.LOCALMUSIC_UPDATE_REPOSITORY ?? pkg.updateRepository ?? '') },
  server: { host: '127.0.0.1', port: 1420, strictPort: true, watch: { ignored: ['**/src-tauri/**'] } },
  build: { target: ['es2022', 'safari15'] }
}));
