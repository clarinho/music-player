<script lang="ts">
  import { FolderPlus, Play, Shuffle } from 'lucide-svelte';
  import { untrack, type Snippet } from 'svelte';
  import { app } from '../lib/app.svelte';
  import { addFolder } from '../lib/library';
  import { Pager } from '../lib/pager.svelte';
  import { plural, longDuration } from '../lib/format';
  import TrackList from './TrackList.svelte';

  let {
    title, eyebrow, params, sortable = false, numbering = 'index', showAlbum = true, art, emptyText, clientSort,
  }: {
    title: string;
    eyebrow?: string;
    params: Record<string, unknown>;
    sortable?: boolean;
    numbering?: 'index' | 'track';
    showAlbum?: boolean;
    art?: Snippet;
    emptyText?: string;
    /** Album views order by disc/track number, which the backend cannot sort by. */
    clientSort?: 'track';
  } = $props();

  const pager = new Pager();
  let sort = $state('title');
  let includeMissing = $state(false);

  const query = $derived({ ...params, ...(sortable ? { sort } : {}), ...(includeMissing ? { includeMissing: true } : {}), ...(clientSort ? { limit: 500 } : {}) });
  const key = $derived(JSON.stringify(query));
  let lastKey = '';

  $effect(() => {
    const version = app.libraryVersion; // reload on library.changed
    const k = key;
    untrack(() => { void pager.load(query, k === lastKey && version > 0); lastKey = k; });
  });

  const items = $derived.by(() => {
    if (clientSort !== 'track') return pager.items;
    const n = (v: unknown) => { const x = parseInt(String(v ?? ''), 10); return Number.isFinite(x) ? x : 1e9; };
    return [...pager.items].sort((a, b) => n(a.metadata?.trackNumber) - n(b.metadata?.trackNumber) || a.title.localeCompare(b.title));
  });
  const totalTime = $derived(items.reduce((sum, t) => sum + (t.duration || 0), 0));

  function play(index: number) {
    if (clientSort) return app.playTracks(items.map(t => t.id), index);
    return pager.play(index);
  }
  async function shuffle() {
    if (!clientSort) return pager.shuffle();
    if (!app.player.shuffle) await app.run('player.shuffle', { enabled: true });
    await app.playTracks(items.map(t => t.id), Math.floor(Math.random() * items.length));
  }
  const librarySearch = $derived(typeof params.search === 'string' && params.search.length > 0);
</script>

<header class="header" class:with-art={!!art}>
  {#if art}{@render art()}{/if}
  <div class="titles">
    {#if eyebrow}<span class="label">{eyebrow}</span>{/if}
    <h1 class="truncate">{title}</h1>
    <p class="muted num">
      {#if pager.loading && !pager.items.length}&nbsp;{:else}{plural(pager.total, 'song')}{#if clientSort && totalTime} · {longDuration(totalTime)}{/if}{/if}
    </p>
  </div>
  <div class="actions">
    <button class="btn primary" disabled={!pager.total} onclick={() => play(0)}><Play size={14} fill="currentColor" /> Play</button>
    <button class="btn" disabled={!pager.total} onclick={shuffle}><Shuffle size={14} /> Shuffle</button>
    {#if sortable}
      <label class="sr-only" for="sort">Sort by</label>
      <select id="sort" class="input sort" bind:value={sort}>
        <option value="title">Title</option>
        <option value="artist">Artist</option>
        <option value="album">Album</option>
        <option value="recent">Recently added</option>
        <option value="played">Recently played</option>
      </select>
      <label class="missing faint" title="Show tracks whose files can no longer be found">
        <input type="checkbox" bind:checked={includeMissing} /> Missing files
      </label>
    {/if}
  </div>
</header>

{#if pager.error}
  <p class="state error">{pager.error}</p>
{:else if !pager.loading}
  <TrackList tracks={items} total={clientSort ? items.length : pager.total} onplay={play} loadMore={clientSort ? undefined : () => pager.more()} {numbering} {showAlbum}>
    {#snippet empty()}
      <div class="state">
        {#if librarySearch}
          <p>No songs match “{params.search}”.</p>
        {:else if emptyText}
          <p class="muted">{emptyText}</p>
        {:else}
          <p class="big">Your library is empty</p>
          <p class="muted">Add a folder of music, or import a track from a link.</p>
          <div class="row">
            <button class="btn primary" onclick={addFolder}><FolderPlus size={15} /> Add folder</button>
            <button class="btn" onclick={() => app.go({ kind: 'imports' })}>Import a link</button>
          </div>
          {#if app.info && !app.info.tools.ffprobe}
            <p class="error small">FFprobe was not found. Install FFmpeg (or set LOCALMUSIC_FFPROBE) so music folders can be scanned.</p>
          {/if}
        {/if}
      </div>
    {/snippet}
  </TrackList>
{/if}

<style>
  .header { display: flex; align-items: flex-end; gap: 20px; padding: 28px 28px 18px; flex-wrap: wrap; }
  .titles { flex: 1; min-width: 200px; display: flex; flex-direction: column; gap: 4px; }
  h1 { margin: 0; font-size: 26px; font-weight: 650; letter-spacing: -0.02em; line-height: 1.15; }
  .header.with-art h1 { font-size: 30px; }
  p { margin: 0; }
  .actions { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
  .sort { height: 30px; }
  .missing { display: flex; align-items: center; gap: 6px; font-size: 12px; padding-left: 4px; }
  .missing input { accent-color: var(--accent); margin: 0; }
  .state { padding: 56px 28px; text-align: center; display: flex; flex-direction: column; align-items: center; gap: 8px; }
  .state .big { font-size: 17px; font-weight: 600; }
  .state .row { display: flex; gap: 8px; margin-top: 10px; }
  .error { color: var(--danger); }
  .small { font-size: 12px; margin-top: 10px; max-width: 420px; }
</style>
