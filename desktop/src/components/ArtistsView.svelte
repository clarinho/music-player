<script lang="ts">
  import { ChevronRight, UserRound } from 'lucide-svelte';
  import { call } from '../lib/bridge';
  import { app } from '../lib/app.svelte';
  import { errorText, plural } from '../lib/format';
  import type { Artist } from '../lib/types';

  let artists = $state<Artist[]>([]);
  let loading = $state(true);
  let error = $state<string | null>(null);

  $effect(() => {
    void app.libraryVersion;
    call<Artist[]>('library.artists')
      .then(result => { artists = result; error = null; })
      .catch(e => (error = errorText(e)))
      .finally(() => (loading = false));
  });
  const shown = $derived.by(() => {
    const q = app.search.trim().toLowerCase();
    return q ? artists.filter(a => a.artist.toLowerCase().includes(q)) : artists;
  });
</script>

<header class="header">
  <h1>Artists</h1>
  <p class="muted num">{loading ? ' ' : plural(shown.length, 'artist')}</p>
</header>

{#if error}
  <p class="state error">{error}</p>
{:else if !loading && !shown.length}
  <p class="state muted">{app.search ? `No artists match “${app.search}”.` : 'Artists appear here once your library has music.'}</p>
{:else}
  <ul class="list">
    {#each shown as artist (artist.artist)}
      <li>
        <button class="row" onclick={() => app.go({ kind: 'artist', artist: artist.artist })}>
          <span class="avatar"><UserRound size={16} strokeWidth={1.5} /></span>
          <span class="name truncate">{artist.artist || 'Unknown artist'}</span>
          <span class="faint num">{plural(artist.tracks, 'song')}</span>
          <ChevronRight size={15} class="faint" />
        </button>
      </li>
    {/each}
  </ul>
{/if}

<style>
  .header { padding: 28px 28px 18px; }
  h1 { margin: 0 0 4px; font-size: 26px; font-weight: 650; letter-spacing: -0.02em; }
  p { margin: 0; }
  .list { list-style: none; margin: 0; padding: 0 20px 24px; }
  .row { display: flex; align-items: center; gap: 12px; width: 100%; height: 48px; padding: 0 8px; border: 0; border-radius: var(--radius-sm); background: transparent; text-align: left; }
  .row:hover { background: var(--fill-1); }
  .avatar { display: grid; place-items: center; width: 32px; height: 32px; border-radius: 50%; background: var(--fill-2); color: var(--text-2); flex: none; }
  .name { flex: 1; font-weight: 500; }
  .state { padding: 56px 28px; text-align: center; }
  .error { color: var(--danger); }
</style>
