<script lang="ts">
  import { AudioLines, Clock3, Disc3, Download, FolderPlus, Heart, ListMusic, LoaderCircle, Plus, UserRound } from 'lucide-svelte';
  import { app, type View } from '../lib/app.svelte';
  import { addFolder } from '../lib/library';
  import { playlistItems } from '../lib/actions';
  import { ui } from '../lib/ui.svelte';

  const nav: { label: string; view: View; icon: typeof AudioLines }[] = [
    { label: 'Songs', view: { kind: 'songs' }, icon: AudioLines },
    { label: 'Liked', view: { kind: 'liked' }, icon: Heart },
    { label: 'Recently added', view: { kind: 'recent' }, icon: Clock3 },
    { label: 'Albums', view: { kind: 'albums' }, icon: Disc3 },
    { label: 'Artists', view: { kind: 'artists' }, icon: UserRound },
  ];

  let creating = $state(false);
  let name = $state('');
  let input = $state<HTMLInputElement>();

  const scan = $derived(app.activeJobs.find(j => j.type === 'scan'));
  const importing = $derived(app.activeJobs.some(j => j.type === 'import' && j.state !== 'awaiting_confirmation'));

  function active(view: View) {
    const v = app.view;
    if (view.kind === 'albums') return v.kind === 'albums' || v.kind === 'album';
    if (view.kind === 'artists') return v.kind === 'artists' || v.kind === 'artist';
    return v.kind === view.kind;
  }

  async function startCreate() {
    creating = true; name = '';
    await Promise.resolve();
    input?.focus();
  }
  async function create() {
    // Enter submits, then the input's blur fires as it unmounts: create only once.
    if (!creating) return;
    const value = name.trim();
    creating = false;
    if (!value) return;
    const id = await app.createPlaylist(value);
    if (id) app.go({ kind: 'playlist', id });
  }

  // Accept tracks dragged from lists onto a playlist.
  let dropTarget = $state<number | null>(null);
  function drop(event: DragEvent, id: number) {
    dropTarget = null;
    const data = event.dataTransfer?.getData('application/x-localmusic-tracks');
    if (!data) return;
    event.preventDefault();
    void app.addToPlaylist(id, JSON.parse(data));
  }
</script>

<aside class="sidebar glass pane">
  <div class="brand">
    <span class="mark" aria-hidden="true"></span>
    <span>Local Music</span>
  </div>

  <nav aria-label="Library">
    {#each nav as item (item.label)}
      <button class="item" class:active={active(item.view)} aria-current={active(item.view) ? 'page' : undefined} onclick={() => app.go(item.view)}>
        <item.icon size={16} strokeWidth={1.75} />
        <span>{item.label}</span>
      </button>
    {/each}
    <button class="item" class:active={app.view.kind === 'imports'} aria-current={app.view.kind === 'imports' ? 'page' : undefined} onclick={() => app.go({ kind: 'imports' })}>
      <Download size={16} strokeWidth={1.75} />
      <span>Imports</span>
      {#if app.awaitingConfirmation}
        <span class="badge" title="Imports waiting for you to choose a match">{app.awaitingConfirmation}</span>
      {:else if importing}
        <LoaderCircle size={14} class="spin faint" />
      {/if}
    </button>
  </nav>

  <div class="section">
    <span class="label">Playlists</span>
    <button class="icon-btn small" aria-label="New playlist" title="New playlist" onclick={startCreate}><Plus size={15} /></button>
  </div>

  <div class="playlists">
    {#if creating}
      <form class="create" onsubmit={e => { e.preventDefault(); create(); }}>
        <input class="input" bind:this={input} bind:value={name} placeholder="Playlist name" maxlength="200"
          onblur={create} onkeydown={e => { if (e.key === 'Escape') { creating = false; } }} />
      </form>
    {/if}
    {#each app.playlists as playlist (playlist.id)}
      <button
        class="item playlist" class:active={app.view.kind === 'playlist' && app.view.id === playlist.id} class:drop={dropTarget === playlist.id}
        onclick={() => app.go({ kind: 'playlist', id: playlist.id })}
        ondragover={e => { if (e.dataTransfer?.types.includes('application/x-localmusic-tracks')) { e.preventDefault(); dropTarget = playlist.id; } }}
        ondragleave={() => (dropTarget = null)}
        ondrop={e => drop(e, playlist.id)}
      >
        <ListMusic size={16} strokeWidth={1.75} />
        <span class="truncate">{playlist.name}</span>
        <span class="count faint num">{playlist.tracks ?? ''}</span>
      </button>
    {:else}
      {#if !creating}<p class="empty faint">Create a playlist to collect songs.</p>{/if}
    {/each}
  </div>

  <div class="footer">
    {#if scan}
      <div class="scan">
        <div class="row"><span class="truncate">{scan.state === 'discovering' ? 'Finding files…' : 'Scanning library'}</span>
          {#if scan.total}<span class="faint num">{scan.processed ?? 0}/{scan.total}</span>{/if}</div>
        <div class="progress" class:indeterminate={!scan.total}><span style:width={scan.total ? `${((scan.processed ?? 0) / scan.total) * 100}%` : undefined}></span></div>
      </div>
    {/if}
    <button class="btn ghost add" onclick={addFolder}><FolderPlus size={15} strokeWidth={1.75} /> Add folder</button>
  </div>
</aside>

<style>
  .sidebar { display: flex; flex-direction: column; min-height: 0; padding: 14px 10px 10px; gap: 2px; }
  .brand { display: flex; align-items: center; gap: 9px; padding: 2px 8px 16px; font-weight: 600; letter-spacing: -0.01em; font-size: 14px; }
  .mark { width: 14px; height: 14px; border-radius: 50%; background: radial-gradient(circle at 35% 35%, #fff 0 22%, rgba(255,255,255,0.35) 23% 100%); }
  nav { display: flex; flex-direction: column; gap: 1px; }
  .item {
    display: flex; align-items: center; gap: 10px; width: 100%; height: 32px; padding: 0 10px;
    border: 0; border-radius: var(--radius-sm); background: transparent; color: var(--text-2); text-align: left; font-weight: 500;
  }
  .item :global(svg) { flex: none; }
  .item > span:first-of-type { flex: 1; }
  .item:hover { color: var(--text); background: var(--fill-1); }
  .item.active { color: var(--text); background: var(--fill-2); }
  .item.drop { background: var(--fill-3); box-shadow: inset 0 0 0 1px var(--accent); }
  .section { display: flex; align-items: center; justify-content: space-between; padding: 18px 4px 6px 10px; }
  .playlists { flex: 1; min-height: 0; overflow-y: auto; display: flex; flex-direction: column; gap: 1px; margin: 0 -4px; padding: 0 4px; }
  .count { font-size: 11px; }
  .create { padding: 2px 0 4px; }
  .create .input { width: 100%; height: 30px; }
  .empty { padding: 4px 10px; margin: 0; font-size: 12px; }
  .footer { display: flex; flex-direction: column; gap: 8px; padding-top: 8px; border-top: 1px solid var(--line); margin-top: 6px; }
  .add { justify-content: flex-start; width: 100%; padding: 0 10px; }
  .scan { display: flex; flex-direction: column; gap: 6px; padding: 4px 10px 2px; font-size: 12px; }
  .scan .row { display: flex; justify-content: space-between; gap: 8px; }
</style>
