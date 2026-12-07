<script lang="ts" module>
  // One shared observer for lazy artwork: a row only asks for its cover once on screen.
  const callbacks = new WeakMap<Element, () => void>();
  let observer: IntersectionObserver | null = null;
  export function seen(node: Element, callback: () => void) {
    observer ??= new IntersectionObserver(entries => {
      for (const entry of entries) if (entry.isIntersecting) { callbacks.get(entry.target)?.(); observer!.unobserve(entry.target); }
    }, { rootMargin: '200px' });
    callbacks.set(node, callback);
    observer.observe(node);
    return { destroy: () => { observer?.unobserve(node); callbacks.delete(node); } };
  }
</script>

<script lang="ts">
  import { Ellipsis, GripVertical, Heart } from 'lucide-svelte';
  import type { Snippet } from 'svelte';
  import { SvelteSet } from 'svelte/reactivity';
  import { app } from '../lib/app.svelte';
  import { trackCover } from '../lib/artwork.svelte';
  import { trackMenu } from '../lib/actions';
  import { duration } from '../lib/format';
  import { ui } from '../lib/ui.svelte';
  import type { Track } from '../lib/types';
  import Cover from './Cover.svelte';

  let {
    tracks, total = tracks.length, onplay, loadMore, showAlbum = true, numbering = 'index',
    reorder, remove, empty,
  }: {
    tracks: Track[];
    total?: number;
    onplay: (index: number) => void;
    loadMore?: () => void;
    showAlbum?: boolean;
    numbering?: 'index' | 'track';
    /** Playlist mode: drag handle reorders; context menu removes the occurrence. */
    reorder?: (from: number, to: number) => void;
    remove?: (index: number) => void;
    empty?: Snippet;
  } = $props();

  const visible = new SvelteSet<number>();
  let dragFrom = $state<number | null>(null);
  let dropAt = $state<number | null>(null);

  function number(track: Track, index: number) {
    if (numbering === 'track') {
      const n = parseInt(String(track.metadata?.trackNumber ?? ''), 10);
      return Number.isFinite(n) && n > 0 ? n : '–';
    }
    return index + 1;
  }

  function menu(event: MouseEvent | HTMLElement, track: Track, index: number) {
    const items = trackMenu(track, remove ? { removeFromPlaylist: () => remove(index) } : {});
    if (event instanceof HTMLElement) ui.openMenuAt(event, items); else ui.openMenu(event, items);
  }

  function keydown(event: KeyboardEvent, track: Track, index: number) {
    const row = event.currentTarget as HTMLElement;
    if (reorder && event.altKey && (event.key === 'ArrowUp' || event.key === 'ArrowDown')) {
      // Alt+↑/↓ reorders playlist rows without a pointer; focus follows the row.
      event.preventDefault();
      const to = index + (event.key === 'ArrowUp' ? -1 : 1);
      if (to >= 0 && to < tracks.length) { reorder(index, to); requestAnimationFrame(() => (row.parentElement?.querySelectorAll<HTMLElement>('[role="row"][tabindex]')[to])?.focus()); }
      return;
    }
    if (event.key === 'Enter') { event.preventDefault(); if (!track.missing) onplay(index); }
    else if (event.key === 'ArrowDown') { event.preventDefault(); (row.nextElementSibling as HTMLElement | null)?.focus(); }
    else if (event.key === 'ArrowUp') { event.preventDefault(); (row.previousElementSibling as HTMLElement | null)?.focus(); }
    else if (event.key === 'ContextMenu' || (event.shiftKey && event.key === 'F10')) {
      event.preventDefault();
      const r = row.getBoundingClientRect();
      ui.openMenu({ x: r.left + 120, y: r.bottom }, trackMenu(track, remove ? { removeFromPlaylist: () => remove(index) } : {}));
    }
  }

  function dragstart(event: DragEvent, track: Track, index: number) {
    if (!event.dataTransfer) return;
    event.dataTransfer.effectAllowed = 'copyMove';
    event.dataTransfer.setData('application/x-localmusic-tracks', JSON.stringify([track.id]));
    event.dataTransfer.setData('text/plain', `${track.title} — ${track.artist}`);
    if (reorder) dragFrom = index;
  }
  function dragover(event: DragEvent, index: number) {
    if (dragFrom === null || !reorder) return;
    event.preventDefault();
    const r = (event.currentTarget as HTMLElement).getBoundingClientRect();
    dropAt = event.clientY < r.top + r.height / 2 ? index : index + 1;
  }
  function drop(event: DragEvent) {
    if (dragFrom === null || dropAt === null || !reorder) return;
    event.preventDefault();
    const to = dropAt > dragFrom ? dropAt - 1 : dropAt;
    if (to !== dragFrom) reorder(dragFrom, to);
    dragFrom = dropAt = null;
  }

  function sentinel(node: Element) {
    const io = new IntersectionObserver(entries => { if (entries[0].isIntersecting) loadMore?.(); }, { rootMargin: '600px' });
    io.observe(node);
    return { destroy: () => io.disconnect() };
  }
</script>

{#if tracks.length === 0}
  {@render empty?.()}
{:else}
  <div class="list" class:no-album={!showAlbum} class:reorderable={!!reorder} role="grid" tabindex="-1" aria-label="Songs" aria-rowcount={total + 1} ondragend={() => (dragFrom = dropAt = null)}>
    <div class="head" role="row">
      <span class="n" role="columnheader">#</span><span role="columnheader">Title</span>{#if showAlbum}<span role="columnheader">Album</span>{/if}<span role="columnheader"><span class="sr-only">Liked</span></span><span class="d" role="columnheader">Time</span><span role="columnheader"><span class="sr-only">Actions</span></span>
    </div>
    {#each tracks as track, index (reorder ? `${index}:${track.id}` : track.id)}
      {@const current = app.player.trackId === track.id}
      <div
        class="row" role="row" tabindex="0" aria-rowindex={index + 2}
        class:current class:missing={!!track.missing}
        class:drop-before={dropAt === index} class:drop-after={dropAt === tracks.length && index === tracks.length - 1}
        aria-label="{track.title} by {track.artist || 'Unknown artist'}{track.missing ? ', file missing' : ''}"
        draggable="true"
        ondblclick={() => !track.missing && onplay(index)}
        oncontextmenu={e => menu(e, track, index)}
        onkeydown={e => keydown(e, track, index)}
        ondragstart={e => dragstart(e, track, index)}
        ondragover={e => dragover(e, index)}
        ondrop={drop}
        use:seen={() => visible.add(track.id)}
      >
        <span class="n num" role="gridcell">
          {#if reorder}<span class="grip" aria-hidden="true"><GripVertical size={14} /></span>{/if}
          {#if current && app.playing}
            <span class="bars" aria-label="Playing"><i></i><i></i><i></i></span>
          {:else}
            <span class="index">{number(track, index)}</span>
          {/if}
          <button class="play" tabindex="-1" aria-label="Play {track.title}" disabled={!!track.missing} onclick={() => onplay(index)}>
            <svg viewBox="0 0 24 24" width="14" height="14" aria-hidden="true"><path d="M7 4.5v15l12-7.5z" fill="currentColor" /></svg>
          </button>
        </span>
        <span class="title" role="gridcell">
          <Cover src={visible.has(track.id) ? trackCover(track) : null} size={36} radius={5} />
          <span class="text">
            <span class="name truncate">{track.title}</span>
            <span class="sub truncate">
              {#if track.missing}<span class="badge warn">File missing</span>{/if}
              {#if track.artist}
                <button class="link" tabindex="-1" onclick={() => app.go({ kind: 'artist', artist: track.artist })}>{track.artist}</button>
              {:else}Unknown artist{/if}
            </span>
          </span>
        </span>
        {#if showAlbum}
          <span class="album truncate" role="gridcell">
            {#if track.album}<button class="link" tabindex="-1" onclick={() => app.go({ kind: 'album', album: track.album, artist: track.artist })}>{track.album}</button>{/if}
          </span>
        {/if}
        <span class="like" role="gridcell">
          <button class="icon-btn small" class:on={!!track.liked} tabindex="-1" aria-label={track.liked ? 'Remove from Liked' : 'Add to Liked'} aria-pressed={!!track.liked} onclick={() => app.like(track)}>
            <Heart size={15} strokeWidth={1.75} fill={track.liked ? 'currentColor' : 'none'} />
          </button>
        </span>
        <span class="d num faint" role="gridcell">{duration(track.duration)}</span>
        <span class="more" role="gridcell">
          <button class="icon-btn small" tabindex="-1" aria-label="More for {track.title}" onclick={e => menu(e.currentTarget, track, index)}><Ellipsis size={16} /></button>
        </span>
      </div>
    {/each}
    {#if loadMore && tracks.length < total}
      <div class="sentinel faint" use:sentinel>Loading…</div>
    {/if}
  </div>
{/if}

<style>
  .list { --cols: 44px minmax(0, 1.4fr) minmax(0, 1fr) 34px 52px 34px; padding: 0 12px 16px; }
  .list.no-album { --cols: 44px minmax(0, 1fr) 34px 52px 34px; }
  .head, .row { display: grid; grid-template-columns: var(--cols); align-items: center; gap: 12px; padding: 0 8px; }
  .head { height: 32px; font-size: 12.5px; color: var(--text-label); border-bottom: 1px solid var(--line); margin-bottom: 4px; position: sticky; top: 0; z-index: 1; }
  .n { text-align: right; position: relative; display: flex; justify-content: flex-end; align-items: center; height: 100%; }
  .d { text-align: right; }
  .row { height: 52px; border-radius: var(--radius-sm); content-visibility: auto; contain-intrinsic-size: auto 52px; position: relative; }
  .row:hover, .row:focus-visible { background: var(--fill-1); }
  .row:focus-visible { outline: none; box-shadow: inset 0 0 0 1px rgba(255,255,255,0.35); }
  .row.current .name { color: var(--text); font-weight: 600; }
  .row.missing { opacity: 0.55; }
  .row.drop-before::before, .row.drop-after::after { content: ''; position: absolute; left: 8px; right: 8px; height: 2px; background: var(--accent); border-radius: 2px; }
  .row.drop-before::before { top: -1px; }
  .row.drop-after::after { bottom: -1px; }
  .index { color: var(--text-3); }
  .row.current .index { color: var(--text); }
  .play { display: none; position: absolute; right: -4px; width: 26px; height: 26px; border: 0; padding: 0; border-radius: 50%; background: transparent; color: var(--text); place-items: center; }
  .row:hover .play:not(:disabled) { display: grid; }
  .row:hover .index, .row:hover .bars { visibility: hidden; }
  .grip { position: absolute; left: -2px; color: var(--text-3); opacity: 0; cursor: grab; display: flex; }
  .row:hover .grip { opacity: 1; }
  .title { display: flex; align-items: center; gap: 12px; min-width: 0; }
  .text { display: flex; flex-direction: column; min-width: 0; gap: 1px; }
  .name { font-size: 13.5px; }
  .sub { font-size: 12px; color: var(--text-2); display: flex; align-items: center; gap: 6px; }
  .album { color: var(--text-2); font-size: 12.5px; }
  .link { border: 0; padding: 0; background: none; color: inherit; font: inherit; text-align: left; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; max-width: 100%; }
  .link:hover { color: var(--text); text-decoration: underline; text-underline-offset: 2px; }
  .like .icon-btn:not(.on), .more .icon-btn { opacity: 0; }
  .row:hover .like .icon-btn, .row:hover .more .icon-btn, .row:focus-within .more .icon-btn, .row:focus-visible .more .icon-btn { opacity: 1; }
  .sentinel { padding: 18px; text-align: center; font-size: 12px; }
  .bars { display: inline-flex; align-items: flex-end; gap: 2px; height: 12px; }
  .bars i { width: 2px; background: var(--accent); border-radius: 1px; animation: eq 0.9s ease-in-out infinite; }
  .bars i:nth-child(2) { animation-delay: -0.3s; } .bars i:nth-child(3) { animation-delay: -0.6s; }
  @keyframes eq { 0%, 100% { height: 3px; } 50% { height: 12px; } }
  @media (max-width: 860px) {
    .list:not(.no-album) { --cols: 36px minmax(0, 1fr) 34px 48px 34px; }
    .list:not(.no-album) .head span:nth-child(3), .album { display: none; }
  }
</style>
