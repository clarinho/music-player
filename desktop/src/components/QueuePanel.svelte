<script lang="ts">
  import { GripVertical, X } from 'lucide-svelte';
  import { app } from '../lib/app.svelte';
  import { trackCover } from '../lib/artwork.svelte';
  import { duration } from '../lib/format';
  import Cover from './Cover.svelte';

  const LIMIT = 150;
  const p = $derived(app.player);
  const cursor = $derived(p.queueIndex < 0 ? -1 : p.playOrder.indexOf(p.queueIndex));
  // Upcoming entries in actual play order; each keeps its canonical index for remove/move.
  const upcoming = $derived(p.playOrder.slice(cursor + 1).map(index => ({ index, id: p.queue[index] })));
  const shown = $derived(upcoming.slice(0, LIMIT));
  const canReorder = $derived(!p.shuffle);

  let dragFrom = $state<number | null>(null);
  let dropAt = $state<number | null>(null);

  function drop(event: DragEvent) {
    event.preventDefault();
    if (dragFrom === null || dropAt === null) return;
    const to = dropAt > dragFrom ? dropAt - 1 : dropAt;
    if (to !== dragFrom) void app.run('queue.move', { from: dragFrom, to });
    dragFrom = dropAt = null;
  }
  function over(event: DragEvent, index: number) {
    if (dragFrom === null) return;
    event.preventDefault();
    const r = (event.currentTarget as HTMLElement).getBoundingClientRect();
    dropAt = event.clientY < r.top + r.height / 2 ? index : index + 1;
  }
  function key(event: KeyboardEvent, index: number) {
    if (event.key === 'Enter') { event.preventDefault(); void app.run('player.play', { index }); }
    if (event.key === 'Delete' || event.key === 'Backspace') { event.preventDefault(); void app.run('queue.remove', { index }); }
    if (canReorder && event.altKey && (event.key === 'ArrowUp' || event.key === 'ArrowDown')) {
      event.preventDefault();
      const to = index + (event.key === 'ArrowUp' ? -1 : 1);
      if (to > p.queueIndex && to < p.queue.length) void app.run('queue.move', { from: index, to });
    }
  }
</script>

<aside class="queue glass pane" aria-label="Queue">
  <header>
    <h2>Queue</h2>
    <button class="icon-btn small" aria-label="Close queue" onclick={() => (app.queueOpen = false)}><X size={16} /></button>
  </header>
  <div class="scroll">
    {#if app.current}
      <span class="label">Now playing</span>
      <div class="item current">
        <Cover src={trackCover(app.current)} size={40} radius={5} />
        <div class="text"><span class="truncate name">{app.current.title}</span><span class="truncate sub">{app.current.artist || 'Unknown artist'}</span></div>
      </div>
    {/if}
    <span class="label next">{p.shuffle ? 'Next up · shuffled' : 'Next up'}</span>
    {#if !upcoming.length}
      <p class="faint empty">{p.repeat === 'all' && p.queue.length ? 'The queue repeats from the start.' : 'Nothing queued after this song.'}</p>
    {:else}
      <div role="grid" tabindex="-1" aria-label="Next up" class="ol" ondragend={() => (dragFrom = dropAt = null)}>
        {#each shown as entry (entry.index)}
          {@const track = app.track(entry.id)}
          <div
            class="item" role="row" tabindex="0" draggable={canReorder}
            class:drop-before={dropAt === entry.index}
            aria-label={track ? `${track.title}, ${track.artist}` : 'Loading'}
            ondblclick={() => app.run('player.play', { index: entry.index })}
            onkeydown={e => key(e, entry.index)}
            ondragstart={e => { dragFrom = entry.index; e.dataTransfer?.setData('text/plain', String(entry.id)); }}
            ondragover={e => over(e, entry.index)}
            ondrop={drop}
          >
            {#if canReorder}<span class="grip" aria-hidden="true"><GripVertical size={13} /></span>{/if}
            <div class="text" role="gridcell">
              <span class="truncate name" class:missing={!!track?.missing}>{track?.title ?? '…'}</span>
              <span class="truncate sub">{track?.missing ? 'File missing · will be skipped' : track?.artist || ''}</span>
            </div>
            <span class="faint num d" role="gridcell">{duration(track?.duration)}</span>
            <button class="icon-btn small rm" aria-label="Remove from queue" tabindex="-1" onclick={() => app.run('queue.remove', { index: entry.index })}><X size={14} /></button>
          </div>
        {/each}
      </div>
      {#if upcoming.length > LIMIT}<p class="faint empty">and {upcoming.length - LIMIT} more</p>{/if}
    {/if}
  </div>
</aside>

<style>
  .queue { grid-area: queue; display: flex; flex-direction: column; min-height: 0; }
  header { display: flex; align-items: center; justify-content: space-between; padding: 14px 12px 8px 18px; }
  h2 { margin: 0; font-size: 15px; font-weight: 600; }
  .scroll { flex: 1; overflow-y: auto; padding: 4px 10px 14px; display: flex; flex-direction: column; }
  .label { padding: 10px 8px 6px; }
  .label.next { padding-top: 18px; }
  .ol { display: flex; flex-direction: column; }
  .item { display: flex; align-items: center; gap: 10px; padding: 7px 8px; border-radius: var(--radius-sm); position: relative; }
  .item:hover, .item:focus-visible { background: var(--fill-1); }
  .item:focus-visible { outline: none; box-shadow: inset 0 0 0 1px rgba(255,255,255,0.35); }
  .item.drop-before::before { content: ''; position: absolute; top: -1px; left: 8px; right: 8px; height: 2px; background: var(--accent); }
  .current { background: var(--fill-1); }
  .text { display: flex; flex-direction: column; min-width: 0; flex: 1; }
  .name { font-size: 13px; }
  .name.missing { color: var(--text-3); text-decoration: line-through; }
  .current .name { font-weight: 600; }
  .sub { font-size: 11.5px; color: var(--text-2); }
  .d { font-size: 11.5px; }
  .grip { color: var(--text-3); display: flex; margin: 0 -4px 0 -4px; opacity: 0; }
  .item:hover .grip { opacity: 1; }
  .rm { opacity: 0; }
  .item:hover .rm, .item:focus-within .rm { opacity: 1; }
  .empty { padding: 4px 8px; margin: 0; font-size: 12px; }
</style>
