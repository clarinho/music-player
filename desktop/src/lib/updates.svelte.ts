// Launch-time update check: yt-dlp (which breaks whenever sites change) and, when a release
// repository is configured, this app. Updating yt-dlp installs a checksum-verified copy into
// the app's data folder; app updates are downloaded from the release page.
import { app } from './app.svelte';
import { call, openRelease } from './bridge';
import { errorText } from './format';
import type { Job, SystemInfo } from './types';

export interface ToolStatus {
  source: 'override' | 'managed' | 'system' | 'missing';
  path?: string;
  installed?: string;
  latest?: string;
  outdated?: boolean;
  canUpdate: boolean;
  error?: string;
}
export interface Release { latest: string; name?: string; url: string }

export const appVersion = __APP_VERSION__;

/** -1, 0 or 1, comparing dotted numbers ("v0.10.0" > "0.9.3"). */
export function compareVersions(a: string, b: string): number {
  const x = a.match(/\d+/g)?.map(Number) ?? [], y = b.match(/\d+/g)?.map(Number) ?? [];
  for (let i = 0; i < Math.max(x.length, y.length); i++) {
    const p = x[i] ?? 0, q = y[i] ?? 0;
    if (p !== q) return p < q ? -1 : 1;
  }
  return 0;
}

class Updates {
  ytDlp = $state<ToolStatus | null>(null);
  release = $state<Release | null>(null);
  deno = $state(true);
  updating = $state(false);
  progress = $state<number | null>(null);
  error = $state<string | null>(null);
  dismissed = $state(false);

  #warned = new Set<string>();
  constructor() {
    // A download that failed the way an old yt-dlp fails: say so once, and refresh the banner.
    app.onJob(job => {
      if (job.state !== 'failed' || job.error?.code !== 'downloader_outdated' || this.#warned.has(job.id)) return;
      this.#warned.add(job.id);
      this.dismissed = false;
      app.notify('A download failed in a way that usually means yt-dlp is out of date. Update it from Imports.', 'error');
      void this.check();
    });
  }

  get appUpdate(): Release | null {
    return this.release && compareVersions(appVersion, this.release.latest) < 0 ? this.release : null;
  }
  get ytDlpUpdate(): boolean { return !!this.ytDlp?.outdated && this.ytDlp.canUpdate; }
  get ytDlpMissing(): boolean { return this.ytDlp?.source === 'missing'; }
  get visible(): boolean { return !this.dismissed && (!!this.appUpdate || this.ytDlpUpdate || this.ytDlpMissing); }

  async #run(method: 'tools.check' | 'tools.update', params: Record<string, unknown> = {}): Promise<Job> {
    const started = await call<Job>(method, params);
    app.trackJob(started);
    const done = await app.waitForJob(started);
    try { await call('jobs.clear', { id: done.id }); app.jobs.delete(done.id); } catch { /* still running elsewhere */ }
    return done;
  }

  async check() {
    try {
      const job = await this.#run('tools.check', { repository: __UPDATE_REPOSITORY__ });
      const data = job as Job & { ytDlp?: ToolStatus; app?: Release; deno?: boolean };
      this.ytDlp = data.ytDlp ?? null;
      this.release = data.app ?? null;
      this.deno = data.deno ?? true;
    } catch { /* offline or busy: the check runs again next launch */ }
  }

  /** Installs the latest yt-dlp. Resolves true when it is current afterwards. */
  async updateYtDlp(): Promise<boolean> {
    if (this.updating) return false;
    this.updating = true; this.error = null; this.progress = null;
    const stop = app.onJob(job => {
      if (job.type === 'tools' && job.state === 'downloading' && job.totalBytes) this.progress = (job.downloadedBytes ?? 0) / job.totalBytes;
    });
    try {
      const job = await this.#run('tools.update');
      if (job.state !== 'completed') throw new Error(job.error?.message ?? 'yt-dlp could not be updated');
      await this.check();
      try { app.info = await call<SystemInfo>('system.info'); } catch { /* keeps the previous tool list */ }
      app.notify(`yt-dlp updated to ${(job as Job & { installed?: string }).installed ?? 'the latest version'}`);
      return true;
    } catch (e) {
      this.error = errorText(e);
      app.notify(this.error, 'error');
      return false;
    } finally {
      stop(); this.updating = false; this.progress = null;
    }
  }

  /** The banner's Update button: yt-dlp first, then the app's release page. */
  async updateAll() {
    if (this.ytDlpUpdate || this.ytDlpMissing) {
      if (!this.ytDlp?.canUpdate) return;
      if (!(await this.updateYtDlp())) return;
    }
    const release = this.appUpdate;
    if (release) {
      try { await openRelease(release.url); } catch (e) { app.notify(errorText(e), 'error'); }
    }
    if (!this.appUpdate && !this.ytDlpUpdate) this.dismissed = true;
  }

  /** Update yt-dlp, then retry the failed job (playlists ask for confirmation again). */
  async updateAndRetry(job: Job) {
    if (!(await this.updateYtDlp())) return;
    try { app.trackJob(await call<Job>('jobs.retry', { id: job.id })); }
    catch (e) { app.notify(errorText(e), 'error'); }
  }
}

export const updates = new Updates();
