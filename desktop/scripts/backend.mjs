import { spawnSync } from 'node:child_process';
import { mkdirSync, copyFileSync, renameSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
const root = fileURLToPath(new URL('../..', import.meta.url));
function run(cmd, args) {
  const result = spawnSync(cmd, args, { cwd: root, stdio: 'inherit', shell: false });
  if (result.status !== 0) throw new Error(`${cmd} failed: ${result.error ?? result.status}`);
}
run('cmake', ['-S', '.', '-B', 'build', '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release']);
run('cmake', ['--build', 'build', '--parallel', '4']);
const rust = spawnSync('rustc', ['-vV'], { encoding: 'utf8' });
const triple = rust.stdout?.match(/^host: (.+)$/m)?.[1];
if (!triple) throw new Error('Rust is required; install the stable toolchain from rustup.rs.');
const extension = process.platform === 'win32' ? '.exe' : '';
const destination = path.join(root, 'desktop/src-tauri/binaries');
mkdirSync(destination, { recursive: true });
const target = path.join(destination, `localmusic-backend-${triple}${extension}`);
// Copy beside the target, then rename over it: a running app keeps its old copy instead of
// blocking the build (ETXTBSY). Windows can't replace a running .exe; close the app there.
copyFileSync(path.join(root, `build/localmusic${extension}`), `${target}.new`);
try { renameSync(`${target}.new`, target); }
catch (error) { throw new Error(`Cannot replace ${target}; close Local Music and try again. (${error.message})`); }
