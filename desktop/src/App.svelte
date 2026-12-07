<script lang="ts">
  import { Download, Search, X } from 'lucide-svelte';
  import { onMount } from 'svelte';
  import { app } from './lib/app.svelte';
  import { ui } from './lib/ui.svelte';
  import { visualizer } from './lib/visualizer/host.svelte';
  import AlbumsView from './components/AlbumsView.svelte';
  import ArtistsView from './components/ArtistsView.svelte';
  import ConfirmDialog from './components/ConfirmDialog.svelte';
  import ContextMenu from './components/ContextMenu.svelte';
  import EditDialog from './components/EditDialog.svelte';
  import ImportsView from './components/ImportsView.svelte';
  import NowPlaying from './components/NowPlaying.svelte';
  import PlayerBar from './components/PlayerBar.svelte';
  import PlaylistView from './components/PlaylistView.svelte';
  import QueuePanel from './components/QueuePanel.svelte';
  import Sidebar from './components/Sidebar.svelte';
  import Toasts from './components/Toasts.svelte';
  import TracksView from './components/TracksView.svelte';
  import Cover from './components/Cover.svelte';
  import { albumCover } from './lib/artwork.svelte';
  import { reportPresence } from './lib/discord';
  import { updates } from './lib/updates.svelte';
  import UpdateBanner from './components/UpdateBanner.svelte';

  let canvas = $state<HTMLCanvasElement>();
  let searchInput = $state<HTMLInputElement>();
  let scroller = $state<HTMLElement>();
  let searchText = $state('');
  let imports = $state<ImportsView>();

  onMount(() => {
    if (!CSS.supports('backdrop-filter', 'blur(1px)') && !CSS.supports('-webkit-backdrop-filter', 'blur(1px)')) document.documentElement.classList.add('no-blur');
    // Check for yt-dlp and app updates once the engine is up.
    void app.start().then(() => { if (app.ready) void updates.check(); });
    if (canvas) void visualizer.mount(canvas);
  });

  // Visualizer follows playback, track changes and the current screen.
  $effect(() => visualizer.setPlaying(app.playing));
  let lastTrack: number | null = null;
  $effect(() => {
    const id = app.player.trackId;
    if (id !== lastTrack) { if (lastTrack !== null) visualizer.trackChanged(); lastTrack = id; }
  });
  $effect(() => visualizer.place(app.nowPlaying ? 'nowPlaying' : 'library'));
  // Discord Rich Presence follows the player (track, pause, seeks, metadata edits).
  $effect(() => reportPresence(app.player, app.current));

  // Debounced search; it applies to list views and switches to Songs from elsewhere.
  let timer: ReturnType<typeof setTimeout>;
  function onSearch(value: string) {
    searchText = value;
    clearTimeout(timer);
    timer = setTimeout(() => {
      app.search = value.trim();
      const k = app.view.kind;
      if (app.search && !['songs', 'liked', 'albums', 'artists'].includes(k)) app.go({ kind: 'songs' });
    }, 160);
  }
  function clearSearch() { onSearch(''); app.search = ''; searchInput?.focus(); }

  // Reset scroll when the view changes.
  $effect(() => { void app.view; scroller?.scrollTo({ top: 0 }); });

  function keydown(event: KeyboardEvent) {
    const target = event.target as HTMLElement;
    const typing = target.closest('input, textarea, select, [contenteditable="true"]');
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'f') { event.preventDefault(); app.nowPlaying = false; searchInput?.focus(); searchInput?.select(); return; }
    if (typing) { if (event.key === 'Escape' && target === searchInput) { clearSearch(); searchInput?.blur(); } return; }
    if (event.key === ' ' && !target.closest('button, [role="menuitem"], [role="switch"]')) { event.preventDefault(); void app.togglePlay(); }
    else if (event.key === '/') { event.preventDefault(); searchInput?.focus(); }
    else if (event.key === 'Escape' && app.nowPlaying && !ui.menu && !ui.confirm && !ui.editing && !ui.visualizerOpen) app.nowPlaying = false;
    else if ((event.ctrlKey || event.metaKey) && event.key === 'ArrowRight') { event.preventDefault(); void app.next(); }
    else if ((event.ctrlKey || event.metaKey) && event.key === 'ArrowLeft') { event.preventDefault(); void app.previous(); }
  }

  function openImports() {
    app.go({ kind: 'imports' });
    setTimeout(() => imports?.focus());
  }

  const view = $derived(app.view);
  const searchParams = $derived(app.search ? { search: app.search } : {});
</script>

<svelte:window onkeydown={keydown} />

<canvas class="visualizer" bind:this={canvas} aria-hidden="true"></canvas>

{#if app.fatal}
  <div class="fatal glass strong" role="alert">
    <h1>Music engine unavailable</h1>
    <p class="muted">{app.fatal}</p>
    <button class="btn primary" onclick={() => location.reload()}>Try again</button>
  </div>
{:else if app.ready}
  <div class="shell" class:queue={app.queueOpen} class:np={app.nowPlaying}>
    {#if !app.nowPlaying}
      <Sidebar />
      <main class="main glass pane">
        {#if updates.visible}<UpdateBanner />{/if}
        <div class="topbar">
          <div class="search">
            <Search size={15} class="faint" />
            <input bind:this={searchInput} value={searchText} oninput={e => onSearch(e.currentTarget.value)}
              placeholder="Search songs, artists, albums" aria-label="Search library" spellcheck="false" />
            {#if searchText}<button class="icon-btn small" aria-label="Clear search" onclick={clearSearch}><X size={14} /></button>{/if}
          </div>
          <button class="btn ghost" onclick={openImports}><Download size={15} /> Import link</button>
        </div>
        <div class="content" bind:this={scroller}>
          {#if view.kind === 'songs'}
            <TracksView title={app.search ? 'Search' : 'Songs'} params={searchParams} sortable />
          {:else if view.kind === 'liked'}
            <TracksView title="Liked" params={{ liked: true, ...searchParams }} sortable emptyText="Songs you like appear here. Use the heart next to any song." />
          {:else if view.kind === 'recent'}
            <TracksView title="Recently added" params={{ sort: 'recent' }} emptyText="Nothing added yet." />
          {:else if view.kind === 'albums'}
            <AlbumsView />
          {:else if view.kind === 'album'}
            {#key `${view.artist}\u0000${view.album}`}
              <TracksView eyebrow={view.artist || 'Unknown artist'} title={view.album || 'Unknown album'} params={{ album: view.album, artist: view.artist }} numbering="track" showAlbum={false} clientSort="track">
                {#snippet art()}<Cover src={albumCover(view.album, view.artist)} size={132} radius={10} />{/snippet}
              </TracksView>
            {/key}
          {:else if view.kind === 'artists'}
            <ArtistsView />
          {:else if view.kind === 'artist'}
            {#key view.artist}
              <TracksView eyebrow="Artist" title={view.artist || 'Unknown artist'} params={{ artist: view.artist, sort: 'album' }} />
            {/key}
          {:else if view.kind === 'playlist'}
            {#key view.id}<PlaylistView id={view.id} />{/key}
          {:else if view.kind === 'imports'}
            <ImportsView bind:this={imports} />
          {/if}
        </div>
      </main>
    {:else}
      <NowPlaying />
    {/if}
    {#if app.queueOpen}<QueuePanel />{/if}
    <PlayerBar />
  </div>
{/if}

<ContextMenu />
{#if ui.confirm}<ConfirmDialog />{/if}
{#if ui.editing}<EditDialog />{/if}
<Toasts />

<style>
  .visualizer { position: fixed; inset: 0; width: 100vw; height: 100vh; z-index: 0; pointer-events: none; display: block; }
  .shell {
    position: relative; z-index: 1; height: 100%; padding: 8px; gap: 8px;
    display: grid; grid-template-columns: 228px minmax(0, 1fr); grid-template-rows: minmax(0, 1fr) auto;
    grid-template-areas: 'sidebar content' 'player player';
  }
  .shell.queue { grid-template-columns: 228px minmax(0, 1fr) 300px; grid-template-areas: 'sidebar content queue' 'player player player'; }
  .shell.np { grid-template-columns: minmax(0, 1fr); grid-template-areas: 'content' 'player'; }
  .shell.np.queue { grid-template-columns: minmax(0, 1fr) 300px; grid-template-areas: 'content queue' 'player player'; }
  .shell :global(.sidebar) { grid-area: sidebar; }
  .main { grid-area: content; display: flex; flex-direction: column; min-height: 0; min-width: 0; overflow: hidden; }
  .topbar { display: flex; align-items: center; gap: 10px; padding: 12px 14px 0 16px; }
  .search { flex: 1; max-width: 420px; display: flex; align-items: center; gap: 8px; height: 34px; padding: 0 6px 0 12px; border-radius: 17px; background: rgba(0,0,0,0.3); border: 1px solid var(--glass-border); }
  .search:focus-within { border-color: rgba(255,255,255,0.28); }
  .search input { flex: 1; min-width: 0; border: 0; background: none; height: 100%; }
  .search input::placeholder { color: var(--text-3); }
  .topbar .btn { margin-left: auto; }
  .content { flex: 1; overflow-y: auto; min-height: 0; }
  .fatal { position: fixed; z-index: 2; left: 50%; top: 50%; transform: translate(-50%, -50%); width: min(420px, calc(100vw - 32px)); padding: 24px; display: flex; flex-direction: column; gap: 10px; align-items: flex-start; }
  .fatal h1 { margin: 0; font-size: 17px; }
  .fatal p { margin: 0 0 6px; overflow-wrap: anywhere; }
  @media (max-width: 700px) {
    .shell, .shell.queue { grid-template-columns: minmax(0, 1fr); grid-template-areas: 'content' 'player'; }
    .shell :global(.sidebar), .shell.queue :global(.queue) { display: none; }
  }
</style>
