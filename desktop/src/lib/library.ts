import { call, pickFolder } from './bridge';
import { app } from './app.svelte';
import { errorText } from './format';
import type { Job } from './types';

export async function addFolder() {
  let path: string | null;
  try { path = await pickFolder(); }
  catch (error) { app.notify(errorText(error), 'error'); return; }
  if (!path) return;
  await scanPath(path);
}

export async function scanPath(path: string, force = false) {
  try {
    const job = await call<Job>('library.scan', { path, ...(force ? { force } : {}) });
    app.trackJob(job);
    app.notify('Scanning folder…');
    const done = await app.waitForJob(job);
    if (done.state === 'completed') {
      const failed = done.failed ? `, ${done.failed} unreadable` : '';
      app.notify(`Scan finished: ${done.imported ?? 0} added or updated${failed}`);
    } else if (done.state === 'failed') {
      app.notify(done.error?.message ?? 'Scan failed', 'error');
    }
  } catch (error) {
    app.notify(errorText(error), 'error');
  }
}

export async function importLink(url: string): Promise<Job | null> {
  try {
    const job = await call<Job>('imports.add', { url: url.trim() });
    app.trackJob(job);
    return job;
  } catch (error) {
    app.notify(errorText(error), 'error');
    return null;
  }
}
