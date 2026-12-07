import { SvelteMap } from 'svelte/reactivity';
import { call, connectEvents, onEvent, BackendError } from './bridge';
import { errorText } from './format';
import { TERMINAL, type Job, type PlayerState, type Playlist, type SystemInfo, type Track } from './types';

export type View =
  | { kind: 'songs' }
  | { kind: 'liked' }
  | { kind: 'recent' }
  | { kind: 'albums' }
  | { kind: 'album'; album: string; artist: string }
  | { kind: 'artists' }
  | { kind: 'artist'; artist: string }
  | { kind: 'playlist'; id: number }
  | { kind: 'imports' };

export interface Toast { id: number; text: string; tone: 'info' | 'error' }

const emptyPlayer: PlayerState = {
  status: 'stopped', paused: true, position: 0, duration: 0, volume: 80, shuffle: false,
  repeat: 'off', queue: [], playOrder: [], queueIndex: -1, trackId: null,
};

class AppState {
  ready = $state(false);
  fatal = $state<string | null>(null);
  info = $state<SystemInfo | null>(null);
  player = $state<PlayerState>({ ...emptyPlayer });
  /** Interpolated playhead, updated every animation frame while playing. */
  position = $state(0);
  playlists = $state<Playlist[]>([]);
  jobs = new SvelteMap<string, Job>();
  tracks = new SvelteMap<number, Track>();
  /** Incremented on `library.changed`; views refetch when it changes. */
  libraryVersion = $state(0);
  view = $state<View>({ kind: 'songs' });
  search = $state('');
  queueOpen = $state(false);
  nowPlaying = $state(false);
  toasts = $state<Toast[]>([]);
  playerError = $state<string | null>(null);

  #positionBase = { value: 0, at: 0 };
  #pendingTracks = new Map<number, Promise<Track | null>>();
  #toastId = 0;
  #seeking = false;

  get current(): Track | null {
    const id = this.player.trackId;
    return id == null ? null : this.track(id);
  }
  get playing() { return this.player.status === 'playing' && !this.player.paused; }

  get visibleJobs(): Job[] {
    return [...this.jobs.values()].filter(j => j.type !== 'artwork' && j.type !== 'tools')
      .sort((a, b) => b.createdAt.localeCompare(a.createdAt));
  }
  get activeJobs(): Job[] { return this.visibleJobs.filter(j => !TERMINAL.has(j.state)); }
  get awaitingConfirmation(): number { return this.visibleJobs.filter(j => j.state === 'awaiting_confirmation').length; }

  async start() {
    try {
      onEvent(event => {
        switch (event.event) {
          case 'player.changed': this.#applyPlayer(event.data); break;
          case 'player.error': this.playerError = event.data.message; this.notify(`Playback stopped: ${event.data.message}`, 'error'); break;
          case 'job.changed': this.jobs.set(event.data.id, event.data); this.#jobListeners.forEach(f => f(event.data)); break;
          case 'library.changed': this.#libraryChanged(); break;
          case 'backend.disconnected': this.fatal = 'The music engine stopped unexpectedly.'; break;
        }
      });
      await connectEvents();
      const [info, player, playlists, jobs] = await Promise.all([
        call<SystemInfo>('system.info'), call<PlayerState>('player.state'),
        call<Playlist[]>('playlists.list'), call<Job[]>('jobs.list'),
      ]);
      this.info = info;
      this.#applyPlayer(player);
      this.playlists = playlists;
      for (const job of jobs) if (!this.jobs.has(job.id)) this.jobs.set(job.id, job);
      this.#clearFinishedArtworkJobs();
      this.ready = true;
      this.fatal = null;
      requestAnimationFrame(this.#tick);
    } catch (error) {
      this.fatal = errorText(error);
    }
  }

  // ---- tracks ---------------------------------------------------------------

  /** Cached track lookup; fetches on a miss and returns null until it arrives. */
  track(id: number): Track | null {
    const cached = this.tracks.get(id);
    if (cached) return cached;
    void this.loadTrack(id);
    return null;
  }
  loadTrack(id: number): Promise<Track | null> {
    let pending = this.#pendingTracks.get(id);
    if (!pending) {
      pending = call<Track>('library.track', { id })
        .then(track => { this.tracks.set(id, track); return track; })
        .catch(() => null)
        .finally(() => this.#pendingTracks.delete(id));
      this.#pendingTracks.set(id, pending);
    }
    return pending;
  }
  remember(tracks: Track[]) { for (const t of tracks) this.tracks.set(t.id, t); }

  async #libraryChanged() {
    this.libraryVersion++;
    const ids = [...this.tracks.keys()];
    this.tracks.clear();
    // Refetch what is on screen in the player/queue; list views reload themselves.
    const keep = new Set([this.player.trackId, ...this.player.queue.slice(0, 200)].filter((x): x is number => x != null));
    for (const id of ids) if (keep.has(id)) void this.loadTrack(id);
    try { this.playlists = await call<Playlist[]>('playlists.list'); } catch { /* keep the old list */ }
  }

  // ---- player ---------------------------------------------------------------

  #applyPlayer(state: PlayerState) {
    // Keep the local volume while a drag is still being sent.
    this.player = this.#volumeTimer ? { ...state, volume: this.#volumeTarget } : state;
    if (!this.#seeking) this.#positionBase = { value: state.position, at: performance.now() };
    if (state.status === 'playing') this.playerError = null;
  }
  #tick = (now: number) => {
    const p = this.player;
    let value = this.#positionBase.value;
    if (p.status === 'playing' && !p.paused && !this.#seeking) value += (now - this.#positionBase.at) / 1000;
    if (p.duration > 0) value = Math.min(value, p.duration);
    if (Math.abs(value - this.position) > 0.01) this.position = value;
    requestAnimationFrame(this.#tick);
  };

  async run<T>(method: string, params: Record<string, unknown> = {}): Promise<T | undefined> {
    try {
      const result = await call<T>(method, params);
      if (method.startsWith('player.') || method.startsWith('queue.')) this.#applyPlayer(result as PlayerState);
      return result;
    } catch (error) {
      this.notify(errorText(error), 'error');
      return undefined;
    }
  }

  playTracks(ids: number[], index = 0) {
    if (!ids.length) return;
    return this.run('queue.set', { tracks: ids.slice(0, 10000), index: Math.min(index, 9999), play: true });
  }
  togglePlay() {
    const p = this.player;
    if (p.queueIndex < 0 && p.queue.length === 0) return;
    if (this.playing || p.status === 'loading') return this.run('player.pause');
    return this.run('player.play', p.queueIndex < 0 ? { index: 0 } : {});
  }
  next() { return this.run('player.next'); }
  previous() { return this.run('player.previous'); }
  beginSeek() { this.#seeking = true; }
  previewSeek(position: number) { this.position = position; this.#positionBase = { value: position, at: performance.now() }; }
  async seek(position: number) {
    const target = Math.max(0, Math.min(position, this.player.duration || 0));
    this.#positionBase = { value: target, at: performance.now() };
    this.position = target;
    await this.run('player.seek', { position: target });
    this.#seeking = false;
    this.#positionBase = { value: target, at: performance.now() };
  }
  #volumeTimer: ReturnType<typeof setTimeout> | null = null;
  #volumeTarget = 0;
  /** Updates locally at once; sends at most one request per 60 ms while dragging. */
  setVolume(volume: number) {
    this.player.volume = volume;
    this.#volumeTarget = Math.round(volume);
    if (this.#volumeTimer) return;
    this.#volumeTimer = setTimeout(async () => {
      this.#volumeTimer = null;
      const sent = this.#volumeTarget;
      await this.run('player.volume', { volume: sent });
      if (this.#volumeTarget !== sent) this.setVolume(this.#volumeTarget);
    }, 60);
  }
  toggleShuffle() { return this.run('player.shuffle', { enabled: !this.player.shuffle }); }
  cycleRepeat() {
    const next = { off: 'all', all: 'one', one: 'off' } as const;
    return this.run('player.repeat', { mode: next[this.player.repeat] });
  }
  enqueue(ids: number[]) {
    return (async () => {
      for (const trackId of ids) if (!(await this.run('queue.append', { trackId }))) return;
      this.notify(ids.length === 1 ? 'Added to queue' : `Added ${ids.length} songs to queue`);
    })();
  }
  /** Append and move directly after the current entry. */
  async playNext(trackId: number) {
    const state = await this.run<PlayerState>('queue.append', { trackId });
    if (!state) return;
    const from = state.queue.length - 1;
    const to = state.queueIndex < 0 ? 0 : state.queueIndex + 1;
    if (from !== to) await this.run('queue.move', { from, to });
    this.notify('Playing next');
  }

  async like(track: Track, liked = !track.liked) {
    const updated = await this.run<Track>('library.like', { id: track.id, liked });
    if (updated) this.tracks.set(updated.id, updated);
  }

  // ---- playlists ------------------------------------------------------------

  async createPlaylist(name: string, tracks: number[] = []): Promise<number | null> {
    const created = await this.run<{ id: number; name: string }>('playlists.create', { name });
    if (!created) return null;
    if (tracks.length) await this.run('playlists.setTracks', { id: created.id, tracks });
    return created.id;
  }
  async addToPlaylist(id: number, tracks: number[]) {
    try {
      const detail = await call<{ items: Track[]; name: string }>('playlists.get', { id });
      const ids = [...detail.items.map(t => t.id), ...tracks];
      if (ids.length > 10000) throw new BackendError('invalid_argument', 'Playlists hold at most 10,000 songs');
      await call('playlists.setTracks', { id, tracks: ids });
      this.notify(`Added to ${detail.name}`);
    } catch (error) { this.notify(errorText(error), 'error'); }
  }

  // ---- jobs -----------------------------------------------------------------

  #jobListeners = new Set<(job: Job) => void>();
  onJob(listener: (job: Job) => void) { this.#jobListeners.add(listener); return () => this.#jobListeners.delete(listener); }

  /** Resolves when the job reaches a terminal state. Handles events that arrive before the response. */
  waitForJob(job: Job): Promise<Job> {
    const known = this.jobs.get(job.id) ?? job;
    if (TERMINAL.has(known.state)) return Promise.resolve(known);
    return new Promise(resolve => {
      const stop = this.onJob(update => {
        if (update.id === job.id && TERMINAL.has(update.state)) { stop(); resolve(update); }
      });
    });
  }
  trackJob(job: Job) { if (!this.jobs.has(job.id) || job.updatedAt >= this.jobs.get(job.id)!.updatedAt) this.jobs.set(job.id, job); }

  async #clearFinishedArtworkJobs() {
    for (const job of [...this.jobs.values()]) {
      if (job.type === 'artwork' && TERMINAL.has(job.state)) {
        this.jobs.delete(job.id);
        void call('jobs.clear', { id: job.id }).catch(() => {});
      }
    }
  }

  // ---- ui -------------------------------------------------------------------

  go(view: View) { this.view = view; this.nowPlaying = false; }
  notify(text: string, tone: Toast['tone'] = 'info') {
    const id = ++this.#toastId;
    this.toasts = [...this.toasts.slice(-2), { id, text, tone }];
    setTimeout(() => { this.toasts = this.toasts.filter(t => t.id !== id); }, tone === 'error' ? 6000 : 2600);
  }
}

export const app = new AppState();

// Pages through library.list for "play all" from views that are lazily loaded.
export async function allTrackIds(params: Record<string, unknown>, limit = 10000): Promise<number[]> {
  const ids: number[] = [];
  for (let offset = 0; ids.length < limit; offset += 500) {
    const page = await call<{ total: number; items: Track[] }>('library.list', { ...params, limit: 500, offset });
    app.remember(page.items);
    ids.push(...page.items.map(t => t.id));
    if (offset + 500 >= page.total) break;
  }
  return ids.slice(0, limit);
}
