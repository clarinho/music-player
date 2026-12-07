import './backend.mjs';
import { spawn } from 'node:child_process';
import { existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
const cwd = fileURLToPath(new URL('..', import.meta.url));
const env = { ...process.env };
// Optional, project-local development headers. Normal installations use pkg-config.
const pkg = path.resolve(cwd, '../.cache/native/usr/lib/x86_64-linux-gnu/pkgconfig');
if (existsSync(pkg)) env.PKG_CONFIG_PATH = [pkg, env.PKG_CONFIG_PATH].filter(Boolean).join(path.delimiter);
const cli = path.join(cwd, 'node_modules/@tauri-apps/cli/tauri.js');
const child = spawn(process.execPath, [cli, ...process.argv.slice(2)], { cwd, env, stdio: 'inherit' });
child.on('exit', code => process.exit(code ?? 1));
for (const signal of ['SIGINT', 'SIGTERM']) process.on(signal, () => child.kill(signal));
