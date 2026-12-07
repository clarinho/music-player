<script lang="ts">
  import { Ellipsis, ListMusic, Pencil, Play, Shuffle, Trash2 } from 'lucide-svelte';
  import { call } from '../lib/bridge';
  import { app } from '../lib/app.svelte';
  import { errorText, longDuration, plural } from '../lib/format';
  import { ui } from '../lib/ui.svelte';
  import type { PlaylistDetail } from '../lib/types';
  import TrackList from './TrackList.svelte';

  let { id }: { id: number } = $props();

  let playlist = $state<PlaylistDetail | null>(null);
  let error = $state<string | null>(null);
  let renaming = $state(false);
  let name = $state('');
  let nameInput = $state<HTMLInputElement>();

  async function load(target: number) {
    try {
      const result = await call<PlaylistDetail>('playlists.get', { id: target });
      if (target !== id) return;
      app.remember(result.items);
      playlist = result; error = null;
    } catch (e) { if (target === id) error = errorText(e); }
  }
  $effect(() => { void app.libraryVersion; void load(id); });
  $effect(() => { void id; renaming = false; });

  const ids = $derived(playlist?.items.map(t => t.id) ?? []);
  const total = $derived(playlist?.items.reduce((s, t) => s + (t.duration || 0), 0) ?? 0);
  const missing = $derived(playlist?.items.filter(t => t.missing).length ?? 0);

  async function save(next: number[]) {
    if (!playlist) return;
    const byId = new Map(playlist.items.map(t => [t.id, t]));
    playlist.items = next.map(i => byId.get(i)!); // optimistic
    try { await call('playlists.setTracks', { id, tracks: next }); }
    catch (e) { app.notify(errorText(e), 'error'); void load(id); }
  }
  function reorder(from: number, to: number) {
    const next = [...ids];
    const [moved] = next.splice(from, 1);
    next.splice(to, 0, moved);
    void save(next);
  }
  function remove(index: number) {
    const next = [...ids];
    next.splice(index, 1);
    void save(next);
  }

  async function startRename() {
    if (!playlist) return;
    name = playlist.name; renaming = true;
    await Promise.resolve();
    nameInput?.select();
  }
  async function rename() {
    if (!renaming || !playlist) return;
    renaming = false;
    const value = name.trim();
    if (!value || value === playlist.name) return;
    playlist.name = value;
    await app.run('playlists.rename', { id, name: value });
  }
  function remove_() {
    if (!playlist) return;
    const target = playlist;
    ui.ask({
      title: 'Delete playlist?', body: `“${target.name}” will be deleted. The songs stay in your library.`, action: 'Delete', danger: true,
      run: async () => { if (await app.run('playlists.delete', { id: target.id })) app.go({ kind: 'songs' }); },
    });
  }
  function more(event: MouseEvent) {
    ui.openMenuAt(event.currentTarget as HTMLElement, [
      { label: 'Rename', icon: Pencil, action: startRename },
      { label: 'Delete playlist', icon: Trash2, danger: true, action: remove_ },
    ]);
  }
  async function shuffle() {
    if (!app.player.shuffle) await app.run('player.shuffle', { enabled: true });
    await app.playTracks(ids, Math.floor(Math.random() * ids.length));
  }
</script>

{#if error}
  <p class="state error">{error}</p>
{:else if playlist}
  <header class="header">
    <div class="art"><ListMusic size={44} strokeWidth={1.25} /></div>
    <div class="titles">
      <span class="label">Playlist</span>
      {#if renaming}
        <form onsubmit={e => { e.preventDefault(); rename(); }}>
          <input class="input title-input" bind:this={nameInput} bind:value={name} maxlength="200" aria-label="Playlist name"
            onblur={rename} onkeydown={e => { if (e.key === 'Escape') renaming = false; }} />
        </form>
      {:else}
        <h1 class="truncate"><button class="title-btn" title="Rename" onclick={startRename}>{playlist.name}</button></h1>
      {/if}
      <p class="muted num">
        {plural(playlist.items.length, 'song')}{#if total} · {longDuration(total)}{/if}
        {#if missing}<span class="badge warn">{missing} missing</span>{/if}
      </p>
    </div>
    <div class="actions">
      <button class="btn primary" disabled={!ids.length} onclick={() => app.playTracks(ids, 0)}><Play size={14} fill="currentColor" /> Play</button>
      <button class="btn" disabled={!ids.length} onclick={shuffle}><Shuffle size={14} /> Shuffle</button>
      <button class="icon-btn" aria-label="Playlist options" onclick={more}><Ellipsis size={18} /></button>
    </div>
  </header>

  <TrackList tracks={playlist.items} onplay={i => app.playTracks(ids, i)} {reorder} {remove}>
    {#snippet empty()}
      <div class="state">
        <p>This playlist is empty.</p>
        <p class="muted">Right-click a song and choose “Add to playlist”, or drag songs onto the playlist in the sidebar.</p>
      </div>
    {/snippet}
  </TrackList>
  {#if playlist.items.length > 1}<p class="hint faint">Drag to reorder, or focus a song and press Alt + ↑/↓.</p>{/if}
{/if}

<style>
  .header { display: flex; align-items: flex-end; gap: 20px; padding: 28px 28px 18px; flex-wrap: wrap; }
  .art { width: 116px; height: 116px; border-radius: 12px; display: grid; place-items: center; color: var(--text-2); background: linear-gradient(145deg, rgba(255,255,255,0.12), rgba(255,255,255,0.03)); border: 1px solid var(--glass-border); flex: none; }
  .titles { flex: 1; min-width: 200px; display: flex; flex-direction: column; gap: 4px; }
  h1 { margin: 0; font-size: 30px; font-weight: 650; letter-spacing: -0.02em; line-height: 1.15; }
  .title-btn { border: 0; padding: 0; background: none; font: inherit; letter-spacing: inherit; max-width: 100%; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; text-align: left; }
  .title-input { font-size: 22px; font-weight: 600; height: 40px; width: min(100%, 420px); }
  p { margin: 0; display: flex; align-items: center; gap: 8px; }
  .actions { display: flex; align-items: center; gap: 8px; }
  .state { padding: 56px 28px; text-align: center; display: flex; flex-direction: column; align-items: center; gap: 6px; }
  .error { color: var(--danger); }
  .hint { padding: 0 28px 24px; font-size: 12px; }
</style>
