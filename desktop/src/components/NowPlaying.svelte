<script lang="ts">
  import { ChevronDown } from 'lucide-svelte';
  import { app } from '../lib/app.svelte';
  import { trackCover } from '../lib/artwork.svelte';
  import { visualizer } from '../lib/visualizer/host.svelte';

  const track = $derived(app.current);
  const cover = $derived(trackCover(track));
  const meta = $derived(track?.metadata);
  const details = $derived([track?.album, meta?.date ? String(meta.date).slice(0, 4) : ''].filter(Boolean).join(' · '));
</script>

<section class="np" aria-label="Now playing">
  <button class="close icon-btn" aria-label="Back to library" title="Back to library" onclick={() => (app.nowPlaying = false)}><ChevronDown size={20} /></button>

  {#if cover}
    <img class="art" src={cover} alt="" draggable="false" />
  {:else if !visualizer.enabled}
    <div class="art placeholder" aria-hidden="true"></div>
  {/if}

  <div class="caption">
    {#if track}
      <h1>{track.title}</h1>
      <p class="artist">{track.artist || 'Unknown artist'}</p>
      {#if details}<p class="faint details">{details}</p>{/if}
    {:else}
      <p class="muted">Nothing is playing. Choose a song from your library.</p>
    {/if}
  </div>
</section>

<style>
  .np { grid-area: content; position: relative; min-height: 0; }
  .close { position: fixed; top: 14px; left: 14px; z-index: 2; background: rgba(0,0,0,0.3); -webkit-backdrop-filter: blur(12px); backdrop-filter: blur(12px); }
  /* Centred where the visualizer places its shape (50%, 39%), sized to sit inside it. */
  .art {
    position: fixed; left: 50%; top: 39%; transform: translate(-50%, -50%);
    width: calc(min(100vw, 100vh) * 0.23); aspect-ratio: 1; object-fit: cover;
    border-radius: 12px; box-shadow: 0 24px 80px rgba(0, 0, 0, 0.6), 0 0 0 1px rgba(255,255,255,0.08);
  }
  .placeholder { background: linear-gradient(145deg, rgba(255,255,255,0.1), rgba(255,255,255,0.02)); }
  .caption { position: absolute; left: 0; right: 0; bottom: 18px; text-align: center; display: flex; flex-direction: column; align-items: center; gap: 4px; padding: 0 24px; }
  h1 { margin: 0; font-size: 26px; font-weight: 650; letter-spacing: -0.02em; max-width: 720px; text-shadow: 0 2px 20px rgba(0,0,0,0.8); }
  p { margin: 0; }
  .artist { font-size: 15px; color: var(--text-2); }
  .details { font-size: 12.5px; }
</style>
