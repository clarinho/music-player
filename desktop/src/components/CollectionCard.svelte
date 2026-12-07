<script lang="ts">
  import { Check, ChevronDown, LoaderCircle, Search, TriangleAlert } from 'lucide-svelte';
  import { call } from '../lib/bridge';
  import { app } from '../lib/app.svelte';
  import { collectionLabel, duration, errorText, needsMatch, plural } from '../lib/format';
  import type { Candidate, CollectionItem, Job } from '../lib/types';

  let { job }: { job: Job } = $props();

  const items = $derived(job.items ?? []);
  const matchMode = $derived(needsMatch(job.provider));
  const reviewing = $derived(job.state === 'awaiting_confirmation');
  const matching = $derived(job.state === 'matching' || job.state === 'resolving' || job.state === 'queued');
  const downloading = $derived(job.state === 'downloading');

  // The user's choices, seeded from the backend's suggestion whenever an item's match list changes.
  let checked = $state<Record<number, boolean>>({});
  let choice = $state<Record<number, string>>({});
  const seeded: Record<number, string> = {};
  $effect(() => {
    items.forEach((item, i) => {
      if (item.state === 'pending' || item.state === 'searching') return;
      const key = `${(item.candidates ?? []).map(c => c.id).join()}|${item.query ?? ''}`;
      if (seeded[i] === key) return;
      seeded[i] = key;
      checked[i] = !!item.selected;
      if (item.selectedId) choice[i] = item.selectedId;
    });
  });

  const selectable = (item: CollectionItem, i: number) =>
    item.state === 'ready' || ((item.state === 'matched' || item.state === 'no_match') && !!choice[i] && !!item.candidates?.length);
  const selectableIndexes = $derived(items.flatMap((item, i) => (selectable(item, i) ? [i] : [])));
  const chosen = $derived(selectableIndexes.filter(i => checked[i]));
  const allChosen = $derived(selectableIndexes.length > 0 && chosen.length === selectableIndexes.length);
  const inLibrary = $derived(items.filter(i => i.state === 'in_library').length);
  const toCheck = $derived(items.filter((item, i) => item.state === 'matched' && item.confidence !== 'high' && !checked[i]).length);
  const noMatch = $derived(items.filter(i => i.state === 'no_match').length);

  const searched = $derived(items.filter(i => i.state !== 'pending' && i.state !== 'searching').length);
  const queue = $derived(items.filter(i => ['queued', 'downloading', 'indexing', 'completed', 'duplicate', 'failed'].includes(i.state)));
  const done = $derived(queue.filter(i => ['completed', 'duplicate', 'failed'].includes(i.state)).length);
  const failed = $derived(queue.filter(i => i.state === 'failed').length);

  let open = $state<number | null>(null);
  let query = $state('');
  let busy = $state(false);
  let error = $state<string | null>(null);

  function toggleAll() {
    const value = !allChosen;
    for (const i of selectableIndexes) checked[i] = value;
  }
  function expand(i: number) {
    if (open === i) { open = null; return; }
    open = i;
    const item = items[i];
    query = item.query ?? [item.artist?.split(',')[0], item.title].filter(Boolean).join(' ');
  }
  function pick(i: number, id: string) { choice[i] = id; checked[i] = true; }

  async function refine(event: SubmitEvent, i: number) {
    event.preventDefault();
    const q = query.trim();
    if (!q) return;
    busy = true; error = null;
    try { app.trackJob(await call<Job>('imports.searchItem', { id: job.id, index: i, query: q })); }
    catch (e) { error = errorText(e); }
    finally { busy = false; }
  }
  async function confirm() {
    if (!chosen.length) return;
    busy = true; error = null;
    const selections = chosen.map(i => (matchMode ? { index: i, candidateId: choice[i] } : { index: i }));
    try { app.trackJob(await call<Job>('imports.confirmCollection', { id: job.id, selections })); open = null; }
    catch (e) { error = errorText(e); }
    finally { busy = false; }
  }
  async function cancel() {
    try { app.trackJob(await call<Job>('jobs.cancel', { id: job.id })); }
    catch (e) { error = errorText(e); }
  }

  function candidate(item: CollectionItem, i: number): Candidate | undefined {
    return item.candidates?.find(c => c.id === choice[i]) ?? item.candidates?.[0];
  }
  function delta(item: CollectionItem, c: Candidate | undefined): { text: string; close: boolean } | null {
    if (!item.duration || !c?.duration) return null;
    const d = c.duration - item.duration;
    if (Math.abs(d) <= 3) return { text: 'same length', close: true };
    return { text: `${d > 0 ? '+' : '−'}${duration(Math.abs(d))}`, close: Math.abs(d) <= 15 };
  }
  const subtitle = $derived([job.artist, items.length ? plural(items.length, 'song') : ''].filter(Boolean).join(' · '));
  const progressText = $derived(
    matching ? (items.length ? `Finding matches on YouTube · ${searched} of ${items.length}` : 'Reading the track list…')
    : downloading ? `Downloading · ${done} of ${queue.length}${failed ? ` · ${failed} failed` : ''}`
    : ''
  );
</script>

<article class="card glass strong" aria-labelledby="collection-{job.id}">
  <header>
    <span class="label">{collectionLabel(job)}{reviewing ? ' · choose songs' : ''}</span>
    <h3 id="collection-{job.id}">{job.name ?? 'Reading link…'}</h3>
    {#if subtitle}<p class="muted num">{subtitle}</p>{/if}
    {#if job.partial}
      <p class="note">
        {job.provider === 'spotify' ? 'Spotify only shares the first 100 songs of a playlist without signing in, so only those are listed.' : 'Only the first 300 songs are listed.'}
      </p>
    {/if}
  </header>

  {#if progressText}
    <div class="status">
      <span class="muted small num">{progressText}</span>
      <div class="progress" class:indeterminate={!items.length}>
        <span style:width={items.length ? `${((matching ? searched / items.length : done / Math.max(1, queue.length)) * 100).toFixed(1)}%` : undefined}></span>
      </div>
    </div>
  {/if}

  {#if items.length}
    {#if reviewing}
      <div class="toolbar">
        <label class="check-all">
          <input type="checkbox" checked={allChosen} indeterminate={chosen.length > 0 && !allChosen} onchange={toggleAll} disabled={!selectableIndexes.length} />
          Select all
        </label>
        <span class="faint small num">
          {chosen.length} of {selectableIndexes.length} selected{inLibrary ? ` · ${inLibrary} already in your library` : ''}
        </span>
      </div>
      {#if matchMode && (toCheck || noMatch)}
        <p class="hint small">
          <TriangleAlert size={13} />
          {#if toCheck}{plural(toCheck, 'match', 'matches')} {toCheck === 1 ? 'is' : 'are'} uncertain and left unchecked; open them to compare.{/if}
          {#if noMatch}{toCheck ? ' ' : ''}{plural(noMatch, 'song')} had no match; search again or leave {noMatch === 1 ? 'it' : 'them'} out.{/if}
        </p>
      {/if}
    {/if}

    <ol class="items" aria-label="Songs in {job.name ?? 'this link'}">
      {#each items as item, i (i)}
        {@const c = candidate(item, i)}
        {@const d = delta(item, c)}
        {@const canPick = reviewing && selectable(item, i)}
        <li class="item" class:dim={item.state === 'skipped' || item.state === 'in_library'} class:open={open === i}>
          <div class="row">
            <span class="lead">
              {#if reviewing}
                <input type="checkbox" aria-label="Include {item.title}" checked={canPick && !!checked[i]} disabled={!canPick}
                  onchange={e => (checked[i] = e.currentTarget.checked)} />
              {:else if item.state === 'searching' || item.state === 'downloading' || item.state === 'indexing'}
                <LoaderCircle size={14} class="spin" />
              {:else if item.state === 'completed' || item.state === 'duplicate'}
                <Check size={14} class="ok" />
              {:else if item.state === 'failed'}
                <TriangleAlert size={14} class="bad" />
              {:else}
                <span class="faint num">{i + 1}</span>
              {/if}
            </span>
            <span class="song">
              <span class="title truncate">{item.title}</span>
              <span class="sub faint truncate">{item.artist}{item.duration ? ` · ${duration(item.duration)}` : ''}</span>
            </span>
            <span class="match">
              {#if item.state === 'in_library'}
                <span class="badge">In library</span>
              {:else if item.state === 'searching' || item.state === 'pending'}
                <span class="faint small">{item.state === 'searching' ? 'Searching…' : ''}</span>
              {:else if item.state === 'failed'}
                <span class="bad small truncate" title={item.error?.message}>{item.error?.code === 'downloader_outdated' ? 'yt-dlp out of date' : 'Failed'}</span>
              {:else if item.state === 'duplicate'}
                <span class="faint small">Already in library</span>
              {:else if item.state === 'skipped'}
                <span class="faint small">Skipped</span>
              {:else if matchMode && item.state === 'no_match'}
                <button class="link small" onclick={() => expand(i)} disabled={!reviewing}>No match · search</button>
              {:else if matchMode && c}
                <button class="pick" onclick={() => expand(i)} disabled={!reviewing} aria-expanded={open === i} title="{c.title} · {c.artist ?? 'unknown uploader'}">
                  <span class="truncate">{c.title}</span>
                  {#if item.confidence !== 'high' && !checked[i] && reviewing}<span class="badge warn">Check</span>{/if}
                  {#if d}<span class="delta num" class:close={d.close}>{d.text}</span>{/if}
                  {#if reviewing}<ChevronDown size={13} />{/if}
                </button>
              {/if}
            </span>
          </div>

          {#if open === i && reviewing && matchMode}
            <div class="detail">
              {#if item.candidates?.length}
                <div class="candidates" role="radiogroup" aria-label="Matches for {item.title}">
                  {#each item.candidates as cand (cand.id)}
                    {@const cd = delta(item, cand)}
                    <label class="candidate" class:selected={choice[i] === cand.id}>
                      <input type="radio" name="c-{job.id}-{i}" checked={choice[i] === cand.id} onchange={() => pick(i, cand.id)} />
                      <span class="radio" aria-hidden="true"></span>
                      <span class="info">
                        <span class="truncate">{cand.title ?? 'Untitled'}</span>
                        <span class="sub faint truncate">Uploaded by {cand.artist ?? 'unknown'}</span>
                      </span>
                      <span class="len num">{duration(cand.duration)}{#if cd}<span class="delta" class:close={cd.close}>{cd.text}</span>{/if}</span>
                    </label>
                  {/each}
                </div>
              {/if}
              {#if item.error}<p class="bad small">{item.error.message}</p>{/if}
              <form class="refine" onsubmit={e => refine(e, i)}>
                <label class="sr-only" for="q-{job.id}-{i}">Search YouTube again</label>
                <input id="q-{job.id}-{i}" class="input" bind:value={query} maxlength="300" placeholder="Search YouTube again" disabled={busy} />
                <button class="btn" disabled={busy || !query.trim()}><Search size={14} /> Search</button>
              </form>
            </div>
          {/if}
        </li>
      {/each}
    </ol>
  {/if}

  {#if error}<p class="bad small">{error}</p>{/if}

  <footer>
    <span class="faint small">
      {#if reviewing}Nothing downloads until you confirm. Each song is saved as its own track.{:else if downloading}Songs are added to your library as they finish.{:else}&nbsp;{/if}
    </span>
    <div class="buttons">
      <button class="btn ghost" onclick={cancel} disabled={busy}>{downloading ? 'Stop' : 'Cancel'}</button>
      {#if !downloading}
        <button class="btn primary" onclick={confirm} disabled={!reviewing || !chosen.length || busy}>
          {chosen.length ? `Download ${plural(chosen.length, 'song')}` : 'Download'}
        </button>
      {/if}
    </div>
  </footer>
</article>

<style>
  .card { padding: 18px; display: flex; flex-direction: column; gap: 12px; }
  header { display: flex; flex-direction: column; gap: 3px; }
  h3 { margin: 2px 0 0; font-size: 17px; font-weight: 600; letter-spacing: -0.01em; }
  p { margin: 0; }
  .small { font-size: 12px; }
  .note { margin-top: 6px; font-size: 12px; color: var(--text-2); padding: 8px 10px; border-radius: var(--radius-sm); background: var(--fill-1); border: 1px solid var(--line); }
  .status { display: flex; flex-direction: column; gap: 6px; }
  .toolbar { display: flex; align-items: center; justify-content: space-between; gap: 12px; padding: 0 10px; }
  .check-all { display: inline-flex; align-items: center; gap: 10px; font-weight: 600; font-size: 13px; }
  .hint { display: flex; align-items: center; gap: 6px; color: var(--text-2); padding: 0 10px; }
  input[type='checkbox'] { width: 15px; height: 15px; margin: 0; accent-color: var(--accent); }
  .items { list-style: none; margin: 0; padding: 0; max-height: 440px; overflow-y: auto; border-top: 1px solid var(--line); border-bottom: 1px solid var(--line); }
  .item { border-bottom: 1px solid var(--line); }
  .item:last-child { border-bottom: 0; }
  .item.dim .song { opacity: 0.5; }
  .item.open { background: var(--fill-1); }
  .row { display: grid; grid-template-columns: 22px minmax(0, 1fr) minmax(0, 0.9fr); align-items: center; gap: 12px; padding: 7px 10px; min-height: 46px; }
  .lead { display: grid; place-items: center; font-size: 12px; color: var(--text-2); }
  .lead :global(.ok) { color: var(--ok); }
  .lead :global(.bad) { color: var(--danger); }
  .song { display: flex; flex-direction: column; min-width: 0; }
  .title { font-weight: 500; }
  .sub { font-size: 12px; }
  .match { display: flex; justify-content: flex-end; min-width: 0; }
  .pick { display: inline-flex; align-items: center; gap: 6px; max-width: 100%; min-width: 0; height: 28px; padding: 0 8px; border: 1px solid transparent; border-radius: var(--radius-sm); background: none; color: var(--text-2); font-size: 12.5px; }
  .pick:hover:not(:disabled) { background: var(--fill-2); color: var(--text); }
  .pick[aria-expanded='true'] { border-color: rgba(157,140,255,0.45); }
  .pick:disabled { color: var(--text-3); }
  .delta { flex: none; font-size: 11px; color: var(--text-3); }
  .delta.close { color: var(--ok); }
  .bad { color: var(--danger); }
  .link { border: 0; padding: 0; background: none; color: var(--text-2); text-decoration: underline; text-underline-offset: 2px; }
  .detail { padding: 2px 10px 12px 44px; display: flex; flex-direction: column; gap: 8px; }
  .candidates { display: flex; flex-direction: column; gap: 2px; }
  .candidate { display: grid; grid-template-columns: 16px minmax(0, 1fr) auto; align-items: center; gap: 10px; padding: 7px 9px; border-radius: var(--radius-sm); border: 1px solid transparent; font-size: 13px; }
  .candidate:hover { background: var(--fill-1); }
  .candidate.selected { background: var(--fill-2); border-color: rgba(157,140,255,0.45); }
  .candidate input { position: absolute; opacity: 0; pointer-events: none; }
  .radio { width: 14px; height: 14px; border-radius: 50%; border: 1.5px solid rgba(255,255,255,0.4); display: grid; place-items: center; }
  .candidate.selected .radio { border-color: var(--accent); }
  .candidate.selected .radio::after { content: ''; width: 6px; height: 6px; border-radius: 50%; background: var(--accent); }
  .candidate:has(input:focus-visible) { box-shadow: 0 0 0 2px var(--accent); }
  .info { display: flex; flex-direction: column; min-width: 0; }
  .len { display: flex; flex-direction: column; align-items: flex-end; font-size: 12px; }
  .refine { display: flex; gap: 8px; }
  .refine .input { flex: 1; }
  footer { display: flex; align-items: center; justify-content: space-between; gap: 12px; flex-wrap: wrap; }
  .buttons { display: flex; gap: 8px; }
</style>
