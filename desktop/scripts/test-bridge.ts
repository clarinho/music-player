// Vite plugin used only in `--mode e2e`. It starts the real C++ backend with a null audio
// device and a throwaway data directory, then exposes it to the page over HTTP:
//   POST /__bridge/call     {method, params} -> {result} | {error}
//   GET  /__bridge/events   server-sent backend events
//   POST /__bridge/artwork  {path} -> data URL (artwork cache only)
//   POST /__bridge/pick     -> the fixture music folder (stands in for the folder dialog)
// The backend token stays in this Node process, as it does in the Tauri host.
import { spawn, spawnSync, type ChildProcess } from 'node:child_process';
import { chmodSync, copyFileSync, existsSync, mkdirSync, readFileSync, realpathSync, rmSync, writeFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { pathToFileURL } from 'node:url';
import net from 'node:net';
import path from 'node:path';
import readline from 'node:readline';
import type { IncomingMessage, ServerResponse } from 'node:http';
import type { Plugin } from 'vite';

const root = path.resolve(import.meta.dirname, '../..');

/** Fixture tracks: tagged FLAC tones (one with embedded art) generated with FFmpeg. */
function makeMusic(dir: string) {
  mkdirSync(dir, { recursive: true });
  const cover = path.join(dir, 'cover.png');
  spawnSync('ffmpeg', ['-v', 'error', '-y', '-f', 'lavfi', '-i', 'gradients=s=300x300:c0=0x334155:c1=0xe2e8f0:d=1', '-frames:v', '1', cover]);
  const tracks = [
    { file: 'Northern Lights.flac', title: 'Northern Lights', artist: 'Aurora Static', album: 'Polar', track: 1, freq: 220, kick: true, art: true },
    { file: 'Glass Harbour.flac', title: 'Glass Harbour', artist: 'Aurora Static', album: 'Polar', track: 2, freq: 330, kick: true, art: true },
    { file: 'Low Tide.flac', title: 'Low Tide', artist: 'Mira Vale', album: 'Shorelines', track: 1, freq: 110, kick: true, art: false },
    { file: 'Paper Planes.flac', title: 'Paper Planes', artist: 'Mira Vale', album: 'Shorelines', track: 2, freq: 440, kick: false, art: false },
    { file: 'Quiet Room.flac', title: 'Quiet Room', artist: 'Oskar Lind', album: 'Interiors', track: 1, freq: 523, kick: false, art: false },
  ];
  for (const t of tracks) {
    // 120 bpm kick (decaying 55 Hz burst every 0.5 s) under a held tone.
    const expr = t.kick ? `0.25*sin(2*PI*${t.freq}*t)+0.7*sin(2*PI*55*t)*exp(-12*mod(t\\,0.5))` : `0.3*sin(2*PI*${t.freq}*t)`;
    const args = ['-v', 'error', '-y', '-f', 'lavfi', '-i', `aevalsrc=${expr}:s=44100:d=40`];
    if (t.art) args.push('-i', cover, '-map', '0:a', '-map', '1:v', '-disposition:v', 'attached_pic', '-c:v', 'png');
    args.push('-metadata', `title=${t.title}`, '-metadata', `artist=${t.artist}`, '-metadata', `album=${t.album}`, '-metadata', `track=${t.track}`, '-metadata', 'date=2024', path.join(dir, t.file));
    const r = spawnSync('ffmpeg', args);
    if (r.status !== 0) throw new Error(`ffmpeg failed for ${t.file}: ${r.stderr}`);
  }
}

/** A Spotify import already waiting for confirmation, as the backend would persist it. */
/** An out-of-date yt-dlp in the app's managed tools folder, and a fake GitHub (served from disk)
 * whose latest yt-dlp release fixes it, plus a newer app release. Both "versions" wrap the fake downloader. */
function fakeReleases(web: string, fake: string, env: NodeJS.ProcessEnv) {
  const wrapper = (version: string, outdated: boolean) =>
    `#!/bin/sh\nif [ "$1" = "--version" ]; then echo ${version}; exit 0; fi\n${outdated ? 'LOCALMUSIC_FAKE_OUTDATED=1 ' : ''}exec "${fake}" "$@"\n`;
  const tools = path.join(web, '..', 'data', 'tools');
  mkdirSync(tools, { recursive: true });
  writeFileSync(path.join(tools, 'yt-dlp'), wrapper('2020.01.01', true));
  chmodSync(path.join(tools, 'yt-dlp'), 0o755);
  const asset = process.arch === 'arm64' ? 'yt-dlp_linux_aarch64' : 'yt-dlp_linux';
  const files = path.join(web, 'files');
  mkdirSync(files, { recursive: true });
  const binary = wrapper('2099.01.01', false);
  writeFileSync(path.join(files, asset), binary);
  writeFileSync(path.join(files, 'SHA2-256SUMS'), `${createHash('sha256').update(binary).digest('hex')}  ${asset}\n`);
  const url = (name: string) => pathToFileURL(path.join(files, name)).href;
  const release = (repo: string, body: object) => {
    mkdirSync(path.join(web, 'repos', repo, 'releases'), { recursive: true });
    writeFileSync(path.join(web, 'repos', repo, 'releases', 'latest'), JSON.stringify(body));
  };
  release('yt-dlp/yt-dlp', { tag_name: '2099.01.01', assets: [{ name: asset, browser_download_url: url(asset) }, { name: 'SHA2-256SUMS', browser_download_url: url('SHA2-256SUMS') }] });
  release('fixture/localmusic', { tag_name: 'v9.9.9', name: '9.9.9', html_url: 'https://github.com/fixture/localmusic/releases/tag/v9.9.9' });
  env.LOCALMUSIC_GITHUB_API_URL = pathToFileURL(web).href;
}

async function seedSpotifyJob(dataDir: string) {
  const { DatabaseSync } = await import('node:sqlite');
  const db = new DatabaseSync(path.join(dataDir, 'library.sqlite3'));
  db.exec('CREATE TABLE IF NOT EXISTS jobs(id TEXT PRIMARY KEY, value TEXT NOT NULL)');
  const now = new Date().toISOString();
  const job = {
    id: '6f1d2c1e-3b0a-4c1e-9a55-000000000001', type: 'import', state: 'awaiting_confirmation', createdAt: now, updatedAt: now,
    url: 'https://open.spotify.com/track/0123456789012345678901', provider: 'spotify',
    metadata: { title: 'Midnight Signal', artist: 'The Relays', album: 'Transmissions', duration: 214, metadataQuality: 'spotify_api' },
    candidates: [
      { id: 'abcdefghijk', url: 'https://www.youtube.com/watch?v=abcdefghijk', title: 'The Relays – Midnight Signal (Official Audio)', artist: 'The Relays', duration: 215 },
      { id: 'bcdefghijkl', url: 'https://www.youtube.com/watch?v=bcdefghijkl', title: 'Midnight Signal (Live at the Roundhouse)', artist: 'Concert Archive', duration: 262 },
      { id: 'cdefghijklm', url: 'https://www.youtube.com/watch?v=cdefghijklm', title: 'midnight signal - slowed + reverb', artist: 'lofi uploads', duration: 301 },
    ],
  };
  db.prepare('INSERT OR REPLACE INTO jobs VALUES(?, ?)').run(job.id, JSON.stringify(job));
  db.close();
}

export function testBridge(): Plugin {
  let child: ChildProcess | null = null;
  let socket: net.Socket | null = null;
  let dataDir = '';
  let musicDir = '';
  let nextId = 1;
  const pending = new Map<number, (message: { result?: unknown; error?: unknown }) => void>();
  const streams = new Set<ServerResponse>();
  let ready: Promise<void> | null = null;

  async function start() {
    // Fixed, git-ignored location, wiped each run (test runners may kill this process uncleanly).
    const base = path.join(root, 'desktop/test-results/e2e-data');
    rmSync(base, { recursive: true, force: true });
    mkdirSync(base, { recursive: true });
    dataDir = path.join(base, 'data');
    musicDir = realpathSync(base) + '/Music';
    mkdirSync(dataDir, { recursive: true });
    makeMusic(musicDir);
    await seedSpotifyJob(dataDir);
    const executable = process.env.LOCALMUSIC_BACKEND ?? path.join(root, 'build/localmusic');
    const env = { ...process.env };
    const fake = path.join(root, 'build/fake_downloader');
    const web = path.join(base, 'web');
    if (!env.LOCALMUSIC_YT_DLP && existsSync(fake)) fakeReleases(web, fake, env);
    // `npm run screenshots` swaps the fake's placeholder search result for believable ones.
    if (process.env.SCREENSHOTS) env.LOCALMUSIC_FAKE_SEARCH = path.join(root, 'tests/fixtures/screenshot-search.json');
    // Spotify embed pages come from the repo's fixtures: <endpoint>/playlist/<id>.
    mkdirSync(path.join(web, 'playlist'), { recursive: true });
    copyFileSync(path.join(root, 'tests/fixtures/spotify-playlist.html'), path.join(web, 'playlist/0123456789012345678901'));
    env.LOCALMUSIC_SPOTIFY_EMBED_URL = pathToFileURL(web).href;
    child = spawn(executable, ['--data-dir', dataDir, '--silent-output'], { stdio: ['ignore', 'pipe', 'inherit'], env });
    const line = await new Promise<string>((resolve, reject) => {
      const rl = readline.createInterface({ input: child!.stdout! });
      rl.once('line', resolve);
      child!.once('exit', code => reject(new Error(`backend exited with ${code}`)));
    });
    const { port, token } = JSON.parse(line);
    socket = net.connect(port, '127.0.0.1');
    await new Promise<void>(resolve => socket!.once('connect', () => resolve()));
    const rl = readline.createInterface({ input: socket });
    rl.on('line', text => {
      const message = JSON.parse(text);
      if (message.id != null) { pending.get(message.id)?.(message); pending.delete(message.id); }
      else if (message.event) for (const s of streams) s.write(`data: ${text}\n\n`);
    });
    await request('events.subscribe', {}, token);
    const cleanup = () => { child?.kill(); rmSync(base, { recursive: true, force: true }); };
    process.on('exit', cleanup);
    for (const signal of ['SIGINT', 'SIGTERM', 'SIGHUP'] as const) process.once(signal, () => { cleanup(); process.exit(0); });
  }

  function request(method: string, params: unknown, token?: string) {
    const id = nextId++;
    return new Promise<{ result?: unknown; error?: unknown }>(resolve => {
      pending.set(id, resolve);
      socket!.write(JSON.stringify({ id, method, params, ...(token ? { token } : {}) }) + '\n');
    });
  }

  async function body(req: IncomingMessage) {
    let text = '';
    for await (const chunk of req) text += chunk;
    return text ? JSON.parse(text) : {};
  }
  function json(res: ServerResponse, status: number, value: unknown) {
    res.statusCode = status;
    res.setHeader('content-type', 'application/json');
    res.end(JSON.stringify(value));
  }

  return {
    name: 'localmusic-test-bridge',
    configureServer(server) {
      ready ??= start();
      server.middlewares.use(async (req, res, next) => {
        if (!req.url?.startsWith('/__bridge/')) return next();
        try {
          await ready;
          if (req.url === '/__bridge/events') {
            res.writeHead(200, { 'content-type': 'text/event-stream', 'cache-control': 'no-cache', connection: 'keep-alive' });
            res.write(': ok\n\n');
            streams.add(res);
            req.on('close', () => streams.delete(res));
            return;
          }
          const input = await body(req);
          if (req.url === '/__bridge/call') {
            const reply = await request(input.method, input.params ?? {});
            return json(res, 200, reply.error ? { error: reply.error } : { result: reply.result });
          }
          if (req.url === '/__bridge/pick') return json(res, 200, { result: musicDir });
          if (req.url === '/__bridge/artwork') {
            const file = realpathSync(String(input.path));
            if (!file.startsWith(realpathSync(path.join(dataDir, 'artwork')) + path.sep)) return json(res, 400, { error: { code: 'invalid', message: 'Invalid artwork path' } });
            return json(res, 200, { result: `data:image/png;base64,${readFileSync(file).toString('base64')}` });
          }
          next();
        } catch (error) {
          json(res, 500, { error: { code: 'bridge_error', message: String(error) } });
        }
      });
    },
  };
}
