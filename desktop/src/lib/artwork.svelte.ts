import { SvelteMap } from 'svelte/reactivity';
import { artworkData, call } from './bridge';
import { app } from './app.svelte';
import type { Job, Track } from './types';

// Covers come from backend jobs: embedded art is extracted, and imports without any get their
// source's cover (YouTube thumbnail, Spotify or Apple artwork) downloaded and cached. Only two run at a time so artwork never
// blocks scans or imports (the backend allows four concurrent jobs in total).
const MAX_ACTIVE = 2;
const covers = new SvelteMap<string, string | null>();
const queue: { key: string; trackId: number }[] = [];
const queued = new Set<string>();
let active = 0;

function pump() {
  while (active < MAX_ACTIVE && queue.length) {
    const { key, trackId } = queue.shift()!;
    active++;
    extract(trackId)
      .then(url => covers.set(key, url))
      .catch(() => covers.set(key, null))
      .finally(() => { active--; queued.delete(key); pump(); });
  }
}

async function extract(trackId: number): Promise<string | null> {
  let job: Job;
  try { job = await call<Job>('library.artwork', { id: trackId }); }
  catch { return null; }
  const done = await app.waitForJob(job);
  app.jobs.delete(job.id);
  void call('jobs.clear', { id: job.id }).catch(() => {});
  if (done.state !== 'completed' || !done.path) return null;
  return artworkData(done.path);
}

function request(key: string, trackId: number) {
  if (covers.has(key) || queued.has(key)) return;
  queued.add(key);
  queue.push({ key, trackId });
  pump();
}

/** Whether the backend can produce a cover for this track. */
function hasArt(track: Track): boolean {
  return !!track.metadata?.hasEmbeddedArtwork || (track.metadata?.artworkUrl ?? '').startsWith('https://');
}

/** Data URL for a track's cover, null if none, undefined while loading. */
export function trackCover(track: Track | null | undefined): string | null | undefined {
  if (!track) return null;
  if (!hasArt(track)) return null;
  const key = `t:${track.id}:${track.modified}`;
  if (!covers.has(key)) request(key, track.id);
  return covers.get(key);
}

const albumLookups = new Set<string>();
/** Cover for an album group: the first track with embedded art, else the first with a source cover. */
export function albumCover(album: string, artist: string): string | null | undefined {
  const key = `a:${artist}\u0000${album}`;
  if (covers.has(key)) return covers.get(key);
  if (!albumLookups.has(key)) {
    albumLookups.add(key);
    call<{ items: Track[] }>('library.list', { album, artist, limit: 25 })
      .then(page => {
        const withArt = page.items.find(t => t.metadata?.hasEmbeddedArtwork) ?? page.items.find(hasArt);
        if (withArt) request(key, withArt.id); else covers.set(key, null);
      })
      .catch(() => covers.set(key, null))
      .finally(() => albumLookups.delete(key));
  }
  return undefined;
}

export function forgetAlbumCovers() {
  for (const key of [...covers.keys()]) if (key.startsWith('a:') && covers.get(key) === null) covers.delete(key);
}
