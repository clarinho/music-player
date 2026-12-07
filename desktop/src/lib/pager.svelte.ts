import { call } from './bridge';
import { app, allTrackIds } from './app.svelte';
import { errorText } from './format';
import type { Page, Track } from './types';

const PAGE = 200;

/** Lazily paged `library.list`. Reloads keep the already-loaded length so lists don't jump. */
export class Pager {
  items = $state<Track[]>([]);
  total = $state(0);
  loading = $state(true);
  error = $state<string | null>(null);
  #params: Record<string, unknown> = {};
  #generation = 0;
  #busy = false;

  async load(params: Record<string, unknown>, keepLength = false) {
    const generation = ++this.#generation;
    const sameQuery = JSON.stringify(params) === JSON.stringify(this.#params);
    this.#params = params;
    const want = keepLength && sameQuery ? Math.max(PAGE, this.items.length) : PAGE;
    if (!keepLength || !sameQuery) this.loading = true;
    try {
      const items: Track[] = [];
      let total = 0;
      for (let offset = 0; offset < want; offset += 500) {
        const page = await call<Page<Track>>('library.list', { ...params, limit: Math.min(500, want - offset), offset });
        items.push(...page.items); total = page.total;
        if (offset + 500 >= total) break;
      }
      if (generation !== this.#generation) return;
      app.remember(items);
      this.items = items; this.total = total; this.error = null;
    } catch (error) {
      if (generation === this.#generation) this.error = errorText(error);
    } finally {
      if (generation === this.#generation) this.loading = false;
    }
  }

  async more() {
    if (this.#busy || this.items.length >= this.total) return;
    this.#busy = true;
    const generation = this.#generation;
    try {
      const page = await call<Page<Track>>('library.list', { ...this.#params, limit: PAGE, offset: this.items.length });
      if (generation !== this.#generation) return;
      app.remember(page.items);
      this.items = [...this.items, ...page.items]; this.total = page.total;
    } catch (error) {
      app.notify(errorText(error), 'error');
    } finally { this.#busy = false; }
  }

  async ids(): Promise<number[]> {
    if (this.items.length >= this.total) return this.items.map(t => t.id);
    return allTrackIds(this.#params);
  }

  async play(index: number) {
    const ids = await this.ids();
    // Missing files are hidden by default, so the queue matches what is on screen.
    await app.playTracks(ids, index);
  }

  async shuffle() {
    const ids = await this.ids();
    if (!ids.length) return;
    if (!app.player.shuffle) await app.run('player.shuffle', { enabled: true });
    await app.playTracks(ids, Math.floor(Math.random() * ids.length));
  }
}
