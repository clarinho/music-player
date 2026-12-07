<script lang="ts">
  import { call } from '../lib/bridge';
  import { app } from '../lib/app.svelte';
  import { errorText, duration, bytes } from '../lib/format';
  import { ui } from '../lib/ui.svelte';
  import type { Track } from '../lib/types';
  import Modal from './Modal.svelte';

  const track = ui.editing!;
  const fields = [
    ['title', 'Title'], ['artist', 'Artist'], ['album', 'Album'], ['albumArtist', 'Album artist'],
    ['genre', 'Genre'], ['date', 'Year / date'], ['trackNumber', 'Track number'],
  ] as const;
  type Key = (typeof fields)[number][0];
  const initial: Record<Key, string> = {
    title: track.title, artist: track.artist, album: track.album,
    albumArtist: String(track.metadata?.albumArtist ?? ''), genre: String(track.metadata?.genre ?? ''),
    date: String(track.metadata?.date ?? ''), trackNumber: String(track.metadata?.trackNumber ?? ''),
  };
  let values = $state({ ...initial });
  let error = $state<string | null>(null);
  let busy = $state(false);

  async function save(event: SubmitEvent) {
    event.preventDefault();
    const changed = Object.fromEntries(fields.map(([k]) => [k, values[k].trim()]).filter(([k, v]) => v !== initial[k as Key]));
    if (!Object.keys(changed).length) { ui.editing = null; return; }
    if ('title' in changed && !changed.title) { error = 'Title cannot be empty'; return; }
    busy = true;
    try {
      const updated = await call<Track>('library.update', { id: track.id, fields: changed });
      app.tracks.set(updated.id, updated);
      ui.editing = null;
    } catch (e) { error = errorText(e); }
    finally { busy = false; }
  }
  const tech = [track.metadata?.codec, track.metadata?.sampleRate ? `${Math.round(Number(track.metadata.sampleRate) / 100) / 10} kHz` : '', bytes(track.size), duration(track.duration)].filter(Boolean).join(' · ');
</script>

<Modal title="Edit info" onclose={() => (ui.editing = null)} width={460}>
  <form onsubmit={save}>
    {#each fields as [key, label] (key)}
      <label class:half={key === 'date' || key === 'trackNumber'}>
        <span class="faint">{label}</span>
        <input class="input" bind:value={values[key]} maxlength="1000" required={key === 'title'} />
      </label>
    {/each}
    <p class="faint note">Changes are saved in your library only; the file’s own tags are not rewritten.</p>
    <p class="faint path" title={track.path}>{tech}<br />{track.path}</p>
    {#if error}<p class="error">{error}</p>{/if}
    <div class="row">
      <button type="button" class="btn ghost" onclick={() => (ui.editing = null)}>Cancel</button>
      <button class="btn primary" disabled={busy}>Save</button>
    </div>
  </form>
</Modal>

<style>
  form { display: flex; flex-wrap: wrap; gap: 10px; }
  label { display: flex; flex-direction: column; gap: 4px; width: 100%; font-size: 12px; }
  label.half { width: calc(50% - 5px); }
  p { margin: 0; width: 100%; font-size: 12px; }
  .path { overflow-wrap: anywhere; font-size: 11.5px; }
  .error { color: var(--danger); }
  .row { display: flex; justify-content: flex-end; gap: 8px; width: 100%; margin-top: 4px; }
</style>
