<script lang="ts">
  import { Download, FolderSearch, LoaderCircle, Play, RotateCcw, X } from 'lucide-svelte';
  import { call } from '../lib/bridge';
  import { app } from '../lib/app.svelte';
  import { importLink } from '../lib/library';
  import { bytes, collectionLabel, errorText, fileName, jobStateLabel, plural, providerLabel } from '../lib/format';
  import { TERMINAL, type Job } from '../lib/types';
  import MatchCard from './MatchCard.svelte';
  import CollectionCard from './CollectionCard.svelte';
  import { updates } from '../lib/updates.svelte';

  let url = $state('');
  let submitting = $state(false);
  let input = $state<HTMLInputElement>();
  let expanded = $state<string | null>(null);

  const matching = $derived(app.visibleJobs.filter(j => j.type === 'import' && (j.provider === 'spotify' || j.provider === 'apple') &&
    (j.state === 'awaiting_confirmation' || (j.state === 'searching' && !!j.candidates) )));
  // Playlists and albums stay as cards while they are listed, reviewed and downloaded.
  const collections = $derived(app.visibleJobs.filter(j => j.type === 'collection' && !TERMINAL.has(j.state)));
  const matchingIds = $derived(new Set([...matching, ...collections].map(j => j.id)));
  const activity = $derived(app.visibleJobs.filter(j => !matchingIds.has(j.id)));
  const finished = $derived(activity.filter(j => TERMINAL.has(j.state)));
  const missingTools = $derived(app.info ? (['yt-dlp', 'ffprobe'] as const).filter(t => !app.info!.tools[t]) : []);

  export function focus() { input?.focus(); }

  // yt-dlp breaks when sites change; these failures are offered an update instead of a plain retry.
  const outdated = (job: Job) => job.error?.code === 'downloader_outdated' || !!job.items?.some(i => i.error?.code === 'downloader_outdated');
  const canUpdateTool = $derived(updates.ytDlp?.canUpdate ?? true);

  async function submit(event: SubmitEvent) {
    event.preventDefault();
    if (!url.trim()) return;
    submitting = true;
    const job = await importLink(url);
    submitting = false;
    if (job) {
      url = '';
      if (job.type === 'collection') app.notify(`Reading the ${collectionLabel(job)}…`);
      else if (job.provider === 'spotify' || job.provider === 'apple') app.notify(`Looking up the ${providerLabel[job.provider]} song…`);
    }
  }

  async function act(method: 'jobs.cancel' | 'jobs.retry' | 'jobs.clear', job: Job) {
    try {
      const result = await call<Job | true>(method, { id: job.id });
      if (method === 'jobs.clear') app.jobs.delete(job.id);
      else if (result && typeof result === 'object') app.trackJob(result);
    } catch (e) { app.notify(errorText(e), 'error'); }
  }
  async function clearFinished() {
    for (const job of finished) await act('jobs.clear', job);
  }

  function title(job: Job) {
    if (job.type === 'scan') return job.path ?? 'Folder scan';
    if (job.type === 'collection') return job.name ?? job.url ?? 'Playlist';
    return job.metadata?.title ?? job.url ?? 'Import';
  }
  function detail(job: Job): string {
    const parts: string[] = [];
    if (job.type === 'import') parts.push(providerLabel[job.provider ?? ''] ?? 'Link');
    else if (job.type === 'collection') parts.push(collectionLabel(job));
    else parts.push('Folder scan');
    if (job.state === 'completed' && job.duplicate) parts.push('Already in your library');
    else if (job.type === 'collection' && job.state === 'completed') parts.push(`${plural(job.completedCount ?? 0, 'song')} added${job.failedCount ? `, ${job.failedCount} failed` : ''}`);
    else parts.push(jobStateLabel(job));
    if (job.type === 'scan' && job.total != null) {
      if (TERMINAL.has(job.state)) parts.push(`${job.imported ?? 0} added or updated, ${job.skipped ?? 0} unchanged${job.failed ? `, ${job.failed} unreadable` : ''}`);
      else parts.push(`${job.processed ?? 0} of ${job.total}`);
    }
    if (job.state === 'downloading' && job.downloadedBytes) parts.push(job.totalBytes ? `${bytes(job.downloadedBytes)} of ${bytes(job.totalBytes)}` : bytes(job.downloadedBytes));
    return parts.join(' · ');
  }
  function progress(job: Job): number | null {
    if (job.type === 'scan' && job.total) return (job.processed ?? 0) / job.total;
    if (job.state === 'downloading' && job.totalBytes) return (job.downloadedBytes ?? 0) / job.totalBytes;
    return null;
  }
  const time = (iso: string) => new Date(iso).toLocaleString(undefined, { month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit' });
</script>

<header class="header">
  <h1>Imports</h1>
  <form class="add" onsubmit={submit}>
    <label class="sr-only" for="import-url">Song, playlist or album link</label>
    <input id="import-url" class="input" bind:this={input} bind:value={url} placeholder="Paste a song, playlist or album link" autocomplete="off" spellcheck="false" disabled={submitting} />
    <button class="btn primary" disabled={!url.trim() || submitting}>
      {#if submitting}<LoaderCircle size={14} class="spin" />{:else}<Download size={14} />{/if} Import
    </button>
  </form>
  <p class="faint help">YouTube, SoundCloud, Spotify and Apple Music songs, playlists and albums. Playlists and albums list every song so you can pick which to download. Spotify and Apple Music audio can’t be downloaded, so each song is matched against YouTube and you confirm the match first.</p>
  {#if updates.ytDlp && !updates.deno && !missingTools.length}
    <p class="faint help">YouTube downloads work best with <a href="https://deno.com" target="_blank" rel="noreferrer">Deno</a> installed; current yt-dlp uses it to solve YouTube’s challenges.</p>
  {/if}
  {#if missingTools.length}
    <p class="warning">
      {missingTools.join(' and ')} {missingTools.length > 1 ? 'are' : 'is'} not installed. Link imports need
      {missingTools.includes('yt-dlp') ? 'a current yt-dlp on PATH (or LOCALMUSIC_YT_DLP)' : ''}{missingTools.length > 1 ? ' and ' : ''}{missingTools.includes('ffprobe') ? 'FFmpeg' : ''}.
    </p>
  {/if}
</header>

{#if collections.length}
  <section class="section">
    <h2 class="label">Playlists and albums</h2>
    <div class="cards">
      {#each collections as job (job.id)}<CollectionCard {job} />{/each}
    </div>
  </section>
{/if}

{#if matching.length}
  <section class="section">
    <h2 class="label">Choose a match</h2>
    <div class="cards">
      {#each matching as job (job.id)}<MatchCard {job} />{/each}
    </div>
  </section>
{/if}

<section class="section">
  <div class="section-head">
    <h2 class="label">Activity</h2>
    {#if finished.length}<button class="btn ghost small" onclick={clearFinished}>Clear finished</button>{/if}
  </div>
  {#if !activity.length}
    <p class="empty muted">No imports or scans yet.</p>
  {:else}
    <ul class="jobs">
      {#each activity as job (job.id)}
        {@const p = progress(job)}
        {@const active = !TERMINAL.has(job.state)}
        <li class="job" class:failed={job.state === 'failed' || job.state === 'interrupted'}>
          <span class="icon">
            {#if active}<LoaderCircle size={16} class="spin" />{:else if job.type === 'scan'}<FolderSearch size={16} strokeWidth={1.75} />{:else}<Download size={16} strokeWidth={1.75} />{/if}
          </span>
          <div class="body">
            <div class="top">
              <span class="name truncate" title={job.type === 'scan' ? job.path : job.url}>{job.type === 'scan' ? fileName(job.path) || job.path : title(job)}</span>
              <span class="when faint num">{time(job.createdAt)}</span>
            </div>
            <span class="detail faint truncate">{detail(job)}</span>
            {#if active && job.state !== 'awaiting_confirmation'}
              <div class="progress" class:indeterminate={p === null}><span style:width={p !== null ? `${p * 100}%` : undefined}></span></div>
            {/if}
            {#if job.state === 'awaiting_confirmation'}
              <span class="detail">Waiting for you to choose a match above.</span>
            {/if}
            {#if job.error && job.state !== 'cancelled'}<span class="error">{job.error.message}</span>{/if}
            {#if outdated(job) && job.state !== 'cancelled'}
              <span class="detail">This usually means yt-dlp is out of date{updates.ytDlp?.installed ? ` (you have ${updates.ytDlp.installed})` : ''}.{canUpdateTool ? '' : ' It is set by LOCALMUSIC_YT_DLP, so update that copy yourself.'}</span>
            {/if}
            {#if job.type === 'collection' && job.items?.some(i => i.state === 'failed')}
              {@const failedItems = job.items.filter(i => i.state === 'failed')}
              <button class="link" onclick={() => (expanded = expanded === job.id ? null : job.id)}>{expanded === job.id ? 'Hide' : 'Show'} failed songs</button>
              {#if expanded === job.id}
                <ul class="errors">{#each failedItems as item (item.sourceUrl)}<li><span class="truncate">{item.title}</span> <span class="faint truncate" title={item.error?.message}>{item.error?.message}</span></li>{/each}</ul>
              {/if}
            {/if}
            {#if job.type === 'scan' && job.errors?.length}
              <button class="link" onclick={() => (expanded = expanded === job.id ? null : job.id)}>{expanded === job.id ? 'Hide' : 'Show'} {job.errors.length} unreadable file{job.errors.length === 1 ? '' : 's'}</button>
              {#if expanded === job.id}
                <ul class="errors">{#each job.errors as e (e.path)}<li><span class="truncate" title={e.path}>{fileName(e.path)}</span> <span class="faint">{e.message}</span></li>{/each}</ul>
              {/if}
            {/if}
          </div>
          <div class="actions">
            {#if job.state === 'completed' && job.trackId}
              <button class="icon-btn small" aria-label="Play" title="Play" onclick={() => app.playTracks([job.trackId!])}><Play size={14} /></button>
            {/if}
            {#if active}
              <button class="btn small ghost" onclick={() => act('jobs.cancel', job)}>Cancel</button>
            {:else}
              {#if outdated(job) && canUpdateTool}
                <button class="btn small primary" onclick={() => updates.updateAndRetry(job)} disabled={updates.updating}>
                  {#if updates.updating}<LoaderCircle size={13} class="spin" />{:else}<RotateCcw size={13} />{/if} Update yt-dlp and retry
                </button>
              {:else if job.state !== 'completed'}
                <button class="btn small" onclick={() => act('jobs.retry', job)} title={job.provider === 'spotify' || job.provider === 'apple' || job.type === 'collection' ? 'Retrying asks you to confirm again' : undefined}><RotateCcw size={13} /> Retry</button>
              {/if}
              <button class="icon-btn small" aria-label="Clear from list" title="Clear from list" onclick={() => act('jobs.clear', job)}><X size={14} /></button>
            {/if}
          </div>
        </li>
      {/each}
    </ul>
  {/if}
</section>

<style>
  .header { padding: 28px 28px 8px; display: flex; flex-direction: column; gap: 12px; }
  h1 { margin: 0; font-size: 26px; font-weight: 650; letter-spacing: -0.02em; }
  .add { display: flex; gap: 8px; max-width: 720px; }
  .add .input { flex: 1; height: 36px; }
  .add .btn { height: 36px; }
  p { margin: 0; }
  .help { font-size: 12px; max-width: 720px; }
  .warning { font-size: 12.5px; color: var(--danger); max-width: 720px; }
  .section { padding: 18px 28px 8px; }
  .section-head { display: flex; align-items: center; justify-content: space-between; }
  h2 { margin: 0 0 10px; }
  .cards { display: flex; flex-direction: column; gap: 12px; max-width: 720px; }
  .empty { padding: 8px 0 24px; }
  .jobs { list-style: none; padding: 0; margin: 0 0 24px; display: flex; flex-direction: column; }
  .job { display: grid; grid-template-columns: 20px minmax(0, 1fr) auto; gap: 12px; align-items: start; padding: 12px 8px; border-bottom: 1px solid var(--line); }
  .job:last-child { border-bottom: 0; }
  .icon { color: var(--text-2); padding-top: 1px; }
  .job.failed .icon { color: var(--danger); }
  .body { display: flex; flex-direction: column; gap: 4px; min-width: 0; }
  .top { display: flex; justify-content: space-between; gap: 12px; }
  .name { font-weight: 500; }
  .when { font-size: 11.5px; flex: none; }
  .detail { font-size: 12px; }
  .error { font-size: 12px; color: var(--danger); overflow-wrap: anywhere; }
  .progress { margin-top: 4px; max-width: 420px; }
  .actions { display: flex; align-items: center; gap: 4px; }
  .link { align-self: flex-start; border: 0; padding: 0; background: none; color: var(--text-2); font-size: 12px; text-decoration: underline; text-underline-offset: 2px; }
  .errors { list-style: none; padding: 0; margin: 2px 0 0; display: flex; flex-direction: column; gap: 3px; font-size: 12px; }
  .errors li { display: flex; gap: 8px; min-width: 0; }
</style>
