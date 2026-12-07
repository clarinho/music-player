// Transport to the native backend. In the desktop app every request goes through the
// Tauri host, which owns the backend process and its token. The `e2e` Vite mode swaps in
// an HTTP bridge served by the dev server (scripts/test-bridge.ts) so the real backend
// can be driven from a normal browser during tests. The token never reaches this code.
import type { BackendEvent } from './types';

export class BackendError extends Error {
  constructor(public code: string, message: string) { super(message); }
}

type Listener = (event: BackendEvent) => void;
const listeners = new Set<Listener>();
const testMode = import.meta.env.MODE === 'e2e';

function toError(raw: unknown): BackendError {
  if (raw && typeof raw === 'object' && 'message' in raw) {
    const { code, message } = raw as { code?: string; message: string };
    return new BackendError(code ?? 'engine_error', message);
  }
  return new BackendError('engine_error', String(raw));
}

async function httpPost<T>(path: string, body: unknown): Promise<T> {
  const response = await fetch(path, { method: 'POST', headers: { 'content-type': 'application/json' }, body: JSON.stringify(body) });
  const payload = await response.json();
  if (!response.ok || 'error' in payload) throw toError(payload.error);
  return payload.result as T;
}

export async function call<T = unknown>(method: string, params: Record<string, unknown> = {}): Promise<T> {
  if (testMode) return httpPost<T>('/__bridge/call', { method, params });
  const { invoke } = await import('@tauri-apps/api/core');
  try { return await invoke<T>('backend_request', { method, params }); }
  catch (error) { throw toError(error); }
}

export async function artworkData(path: string): Promise<string> {
  if (testMode) return httpPost<string>('/__bridge/artwork', { path });
  const { invoke } = await import('@tauri-apps/api/core');
  try { return await invoke<string>('artwork_data', { path }); }
  catch (error) { throw toError(error); }
}

/** Opens a GitHub release page in the default browser (the host only accepts release URLs). */
export async function openRelease(url: string): Promise<void> {
  if (testMode) { window.open(url, '_blank', 'noopener'); return; }
  const { invoke } = await import('@tauri-apps/api/core');
  try { await invoke('open_release', { url }); }
  catch (error) { throw toError(error); }
}

export async function pickFolder(): Promise<string | null> {
  if (testMode) return httpPost<string | null>('/__bridge/pick', {});
  const { open } = await import('@tauri-apps/plugin-dialog');
  const result = await open({ directory: true, multiple: false, title: 'Add music folder' });
  return typeof result === 'string' ? result : null;
}

export function onEvent(listener: Listener): () => void {
  listeners.add(listener);
  return () => listeners.delete(listener);
}

function dispatch(event: BackendEvent) {
  for (const listener of listeners) {
    try { listener(event); } catch (error) { console.error(error); }
  }
}

let connected = false;
export async function connectEvents(): Promise<void> {
  if (connected) return;
  connected = true;
  if (testMode) {
    const source = new EventSource('/__bridge/events');
    source.onmessage = message => dispatch(JSON.parse(message.data));
    return;
  }
  const { listen } = await import('@tauri-apps/api/event');
  await listen<BackendEvent>('backend-event', message => dispatch(message.payload));
}
