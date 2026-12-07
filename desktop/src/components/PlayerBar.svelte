<script lang="ts">
  import { Heart, ListMusic, Maximize2, Minimize2, Pause, Play, Repeat, Repeat1, Shuffle, SkipBack, SkipForward, Sparkles, Volume, Volume1, Volume2, VolumeX, LoaderCircle } from 'lucide-svelte';
  import { app } from '../lib/app.svelte';
  import { trackCover } from '../lib/artwork.svelte';
  import { duration } from '../lib/format';
  import { ui } from '../lib/ui.svelte';
  import Cover from './Cover.svelte';
  import Range from './Range.svelte';
  import VisualizerMenu from './VisualizerMenu.svelte';

  const track = $derived(app.current);
  const p = $derived(app.player);
  const hasQueue = $derived(p.queue.length > 0);
  const loading = $derived(p.status === 'loading');
  let lastVolume = 80;

  const VolumeIcon = $derived(p.volume === 0 ? VolumeX : p.volume < 34 ? Volume : p.volume < 67 ? Volume1 : Volume2);
  function toggleMute() {
    if (p.volume > 0) { lastVolume = p.volume; void app.setVolume(0); }
    else void app.setVolume(lastVolume || 60);
  }
  let vizButton = $state<HTMLButtonElement>();
</script>

<footer class="bar glass" aria-label="Player">
  <div class="now">
    {#if track}
      <button class="art" aria-label="Show now playing" onclick={() => (app.nowPlaying = !app.nowPlaying)}>
        <Cover src={trackCover(track)} size={52} radius={7} />
      </button>
      <div class="meta">
        <span class="title truncate" title={track.title}>{track.title}</span>
        <span class="artist truncate">
          {#if track.artist}<button class="link" onclick={() => app.go({ kind: 'artist', artist: track.artist })}>{track.artist}</button>{:else}Unknown artist{/if}
        </span>
      </div>
      <button class="icon-btn small like" class:on={!!track.liked} aria-pressed={!!track.liked} aria-label={track.liked ? 'Remove from Liked' : 'Add to Liked'} onclick={() => app.like(track)}>
        <Heart size={15} strokeWidth={1.75} fill={track.liked ? 'currentColor' : 'none'} />
      </button>
    {:else if p.trackId != null}
      <Cover src={null} size={52} radius={7} />
    {:else}
      <span class="idle faint">Nothing playing</span>
    {/if}
  </div>

  <div class="center">
    <div class="transport">
      <button class="icon-btn small" class:on={p.shuffle} aria-pressed={p.shuffle} aria-label="Shuffle" title="Shuffle" onclick={() => app.toggleShuffle()}>
        <Shuffle size={16} strokeWidth={p.shuffle ? 2.2 : 1.75} />{#if p.shuffle}<i class="dot"></i>{/if}
      </button>
      <button class="icon-btn" aria-label="Previous" title="Previous" disabled={!hasQueue} onclick={() => app.previous()}><SkipBack size={18} fill="currentColor" /></button>
      <button class="play" aria-label={app.playing ? 'Pause' : 'Play'} disabled={!hasQueue} onclick={() => app.togglePlay()}>
        {#if loading}<LoaderCircle size={18} class="spin" />
        {:else if app.playing}<Pause size={18} fill="currentColor" strokeWidth={0} />
        {:else}<Play size={18} fill="currentColor" strokeWidth={0} style="margin-left:2px" />{/if}
      </button>
      <button class="icon-btn" aria-label="Next" title="Next" disabled={!hasQueue} onclick={() => app.next()}><SkipForward size={18} fill="currentColor" /></button>
      <button class="icon-btn small" class:on={p.repeat !== 'off'} aria-label="Repeat: {p.repeat}" title={p.repeat === 'off' ? 'Repeat' : p.repeat === 'all' ? 'Repeat all' : 'Repeat one'} onclick={() => app.cycleRepeat()}>
        {#if p.repeat === 'one'}<Repeat1 size={16} strokeWidth={2.2} />{:else}<Repeat size={16} strokeWidth={p.repeat === 'all' ? 2.2 : 1.75} />{/if}
        {#if p.repeat !== 'off'}<i class="dot"></i>{/if}
      </button>
    </div>
    <div class="seek">
      <span class="time num">{duration(app.position)}</span>
      <Range label="Seek" value={app.position} max={p.duration || 1} step={0.1} disabled={!p.duration}
        onpointerdown={() => app.beginSeek()} oninput={v => { app.beginSeek(); app.previewSeek(v); }} onchange={v => app.seek(v)} />
      <span class="time num">{duration(p.duration)}</span>
    </div>
    {#if p.status === 'error' || app.playerError}
      <span class="error" role="status">{app.playerError ?? 'Playback error'}</span>
    {/if}
  </div>

  <div class="side">
    <button class="icon-btn" class:on={app.nowPlaying} aria-pressed={app.nowPlaying} aria-label="Now playing view" title="Now playing" onclick={() => (app.nowPlaying = !app.nowPlaying)}>
      {#if app.nowPlaying}<Minimize2 size={16} />{:else}<Maximize2 size={16} />{/if}
    </button>
    <button class="icon-btn" class:on={app.queueOpen} aria-pressed={app.queueOpen} aria-label="Queue" title="Queue" onclick={() => (app.queueOpen = !app.queueOpen)}><ListMusic size={17} /></button>
    <button class="icon-btn" bind:this={vizButton} class:on={ui.visualizerOpen} aria-expanded={ui.visualizerOpen} aria-haspopup="dialog" aria-label="Visualizer settings" title="Visualizer" onclick={() => (ui.visualizerOpen = !ui.visualizerOpen)}><Sparkles size={16} /></button>
    <div class="volume">
      <button class="icon-btn small" aria-label={p.volume === 0 ? 'Unmute' : 'Mute'} onclick={toggleMute}><VolumeIcon size={16} /></button>
      <Range label="Volume" value={p.volume} max={100} step={1} oninput={v => app.setVolume(v)} />
    </div>
  </div>
</footer>

{#if ui.visualizerOpen}<VisualizerMenu anchor={vizButton} />{/if}

<style>
  .bar { grid-area: player; display: grid; grid-template-columns: minmax(180px, 1fr) minmax(320px, 2fr) minmax(180px, 1fr); align-items: center; gap: 16px; padding: 10px 16px; height: 84px; }
  .now { display: flex; align-items: center; gap: 12px; min-width: 0; }
  .art { padding: 0; border: 0; background: none; border-radius: 7px; }
  .meta { display: flex; flex-direction: column; min-width: 0; gap: 2px; }
  .title { font-weight: 600; font-size: 13.5px; }
  .artist { font-size: 12px; color: var(--text-2); }
  .idle { font-size: 12.5px; padding-left: 4px; }
  .link { border: 0; padding: 0; background: none; color: inherit; font: inherit; }
  .link:hover { color: var(--text); text-decoration: underline; text-underline-offset: 2px; }
  .like { flex: none; }
  .center { display: flex; flex-direction: column; align-items: center; gap: 4px; min-width: 0; position: relative; }
  .transport { display: flex; align-items: center; gap: 10px; }
  .transport .icon-btn { position: relative; }
  .dot { position: absolute; bottom: 1px; left: 50%; width: 3px; height: 3px; margin-left: -1.5px; border-radius: 50%; background: currentColor; }
  .play { width: 36px; height: 36px; border-radius: 50%; border: 0; background: var(--text); color: var(--ink); display: grid; place-items: center; transition: transform 0.1s; }
  .play:hover:not(:disabled) { transform: scale(1.05); }
  .play:disabled { opacity: 0.35; }
  .seek { display: flex; align-items: center; gap: 10px; width: 100%; max-width: 560px; }
  .time { font-size: 11px; color: var(--text-3); width: 38px; text-align: center; flex: none; }
  .error { position: absolute; bottom: -14px; font-size: 11px; color: var(--danger); white-space: nowrap; max-width: 100%; overflow: hidden; text-overflow: ellipsis; }
  .side { display: flex; align-items: center; justify-content: flex-end; gap: 2px; }
  .volume { display: flex; align-items: center; gap: 4px; width: 132px; margin-left: 6px; }
  @media (max-width: 900px) {
    .bar { grid-template-columns: minmax(0, 1fr) auto; grid-template-areas: 'now side' 'center center'; height: auto; }
    .now { grid-area: now; } .center { grid-area: center; } .side { grid-area: side; }
    .volume { width: 96px; }
  }
</style>
