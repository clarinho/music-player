<script lang="ts">
  import { untrack } from 'svelte';
  import { SvelteSet } from 'svelte/reactivity';
  import { call } from '../lib/bridge';
  import { app } from '../lib/app.svelte';
  import { albumCover, forgetAlbumCovers } from '../lib/artwork.svelte';
  import { errorText, plural } from '../lib/format';
  import type { Album } from '../lib/types';
  import Cover from './Cover.svelte';
  import { seen } from './TrackList.svelte';

  let albums = $state<Album[]>([]);
  let loading = $state(true);
  let error = $state<string | null>(null);
  const visible = new SvelteSet<string>();

  $effect(() => {
    void app.libraryVersion;
    untrack(forgetAlbumCovers);
    call<Album[]>('library.albums')
      .then(result => { albums = result; error = null; })
      .catch(e => (error = errorText(e)))
      .finally(() => (loading = false));
  });

  const shown = $derived.by(() => {
    const q = app.search.trim().toLowerCase();
    return q ? albums.filter(a => a.album.toLowerCase().includes(q) || a.artist.toLowerCase().includes(q)) : albums;
  });
  const keyOf = (a: Album) => `${a.artist}\u0000${a.album}`;
</script>

<header class="header">
  <h1>Albums</h1>
  <p class="muted num">{loading ? ' ' : plural(shown.length, 'album')}</p>
</header>

{#if error}
  <p class="state error">{error}</p>
{:else if !loading && !shown.length}
  <p class="state muted">{app.search ? `No albums match “${app.search}”.` : 'Albums appear here once your library has music.'}</p>
{:else}
  <div class="grid">
    {#each shown as album (keyOf(album))}
      <button class="card" onclick={() => app.go({ kind: 'album', album: album.album, artist: album.artist })} use:seen={() => visible.add(keyOf(album))}>
        <div class="art">
          <Cover src={visible.has(keyOf(album)) ? albumCover(album.album, album.artist) : null} size={400} radius={10} />
        </div>
        <span class="name truncate">{album.album || 'Unknown album'}</span>
        <span class="sub truncate">{album.artist || 'Unknown artist'} · {plural(album.tracks, 'song')}</span>
      </button>
    {/each}
  </div>
{/if}

<style>
  .header { padding: 28px 28px 18px; }
  h1 { margin: 0 0 4px; font-size: 26px; font-weight: 650; letter-spacing: -0.02em; }
  p { margin: 0; }
  .grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(156px, 1fr)); gap: 18px 16px; padding: 0 28px 28px; }
  .card { display: flex; flex-direction: column; gap: 3px; border: 0; padding: 8px; margin: -8px; border-radius: 12px; background: transparent; text-align: left; min-width: 0; }
  .card:hover { background: var(--fill-1); }
  .art { aspect-ratio: 1; margin-bottom: 8px; }
  .art :global(.cover) { width: 100% !important; height: 100% !important; box-shadow: 0 8px 24px rgba(0,0,0,0.35); }
  .name { font-weight: 550; }
  .sub { font-size: 12px; color: var(--text-2); }
  .state { padding: 56px 28px; text-align: center; }
  .error { color: var(--danger); }
</style>
