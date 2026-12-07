<script lang="ts">
  import { LoaderCircle, Search } from 'lucide-svelte';
  import { call } from '../lib/bridge';
  import { app } from '../lib/app.svelte';
  import { duration, errorText } from '../lib/format';
  import type { Candidate, Job } from '../lib/types';

  let { job }: { job: Job } = $props();

  const meta = $derived(job.metadata ?? {});
  const summary = $derived([meta.artist, meta.album, meta.duration ? duration(meta.duration) : ''].filter(Boolean).join(' · '));
  const searching = $derived(job.state === 'searching' || job.state === 'resolving' || job.state === 'queued');
  const candidates = $derived(job.candidates ?? []);
  let selected = $state<string | null>(null);
  let query = $state('');
  let busy = $state(false);
  let error = $state<string | null>(null);

  // A new candidate list invalidates the previous choice.
  let lastCandidates = '';
  $effect(() => {
    const key = candidates.map(c => c.id).join();
    if (key !== lastCandidates) { lastCandidates = key; selected = null; }
  });
  let seeded = false;
  $effect(() => {
    if (seeded) return;
    const q = job.query ?? [meta.artist, meta.title].filter(Boolean).join(' ');
    if (q) { query = q; seeded = true; }
  });

  function delta(c: Candidate): { text: string; close: boolean } | null {
    if (!meta.duration || !c.duration) return null;
    const d = c.duration - meta.duration;
    if (Math.abs(d) <= 3) return { text: 'Same length', close: true };
    const sign = d > 0 ? '+' : '−';
    return { text: `${sign}${duration(Math.abs(d))}`, close: Math.abs(d) <= 15 };
  }

  async function confirm() {
    if (!selected) return;
    busy = true; error = null;
    try { app.trackJob(await call<Job>('imports.confirm', { id: job.id, candidateId: selected })); }
    catch (e) { error = errorText(e); }
    finally { busy = false; }
  }
  async function refine(event: SubmitEvent) {
    event.preventDefault();
    const q = query.trim();
    if (!q) return;
    busy = true; error = null;
    try { app.trackJob(await call<Job>('imports.search', { id: job.id, query: q })); }
    catch (e) { error = errorText(e); }
    finally { busy = false; }
  }
  async function cancel() {
    try { app.trackJob(await call<Job>('jobs.cancel', { id: job.id })); }
    catch (e) { error = errorText(e); }
  }
  function host(url: string) { try { const u = new URL(url); return u.hostname.replace(/^www\./, '') + u.pathname + u.search; } catch { return url; } }
</script>

<article class="card glass strong" aria-labelledby="match-{job.id}">
  <header>
    <span class="label">{job.provider === 'apple' ? 'Apple Music' : 'Spotify'} song · choose a download</span>
    <h3 id="match-{job.id}">{meta.title ?? 'Song'}</h3>
    {#if summary}<p class="muted num">{summary}</p>{/if}
    {#if meta.metadataQuality === 'title_only'}
      <p class="note">Spotify only provided the title. Artist, album and length are unknown, so check the candidates carefully.</p>
    {/if}
  </header>

  <div class="candidates" role="radiogroup" aria-label="Matches for {meta.title ?? 'this track'}" aria-busy={searching}>
    {#if searching}
      <div class="searching muted"><LoaderCircle size={16} class="spin" /> Searching YouTube…</div>
    {:else}
      {#each candidates as candidate (candidate.id)}
        {@const d = delta(candidate)}
        <label class="candidate" class:selected={selected === candidate.id}>
          <input type="radio" name="match-{job.id}" value={candidate.id} bind:group={selected} />
          <span class="radio" aria-hidden="true"></span>
          <span class="info">
            <span class="title truncate">{candidate.title ?? 'Untitled'}</span>
            <span class="sub truncate faint">Uploaded by {candidate.artist ?? 'unknown'} · {host(candidate.url)}</span>
          </span>
          <span class="len num">
            {duration(candidate.duration)}
            {#if d}<span class="delta" class:close={d.close}>{d.text}</span>{/if}
          </span>
        </label>
      {/each}
    {/if}
  </div>

  <form class="refine" onsubmit={refine}>
    <label class="sr-only" for="q-{job.id}">Search again</label>
    <input id="q-{job.id}" class="input" bind:value={query} maxlength="300" placeholder="Search YouTube again" disabled={busy || searching} />
    <button class="btn" disabled={busy || searching || !query.trim()}><Search size={14} /> Search</button>
  </form>

  {#if error}<p class="error">{error}</p>{/if}

  <footer>
    <span class="faint small">Nothing downloads until you choose a match.</span>
    <div class="buttons">
      <button class="btn ghost" onclick={cancel} disabled={busy}>Cancel</button>
      <button class="btn primary" onclick={confirm} disabled={!selected || busy || searching}>Download selected</button>
    </div>
  </footer>
</article>

<style>
  .card { padding: 18px; display: flex; flex-direction: column; gap: 14px; }
  header { display: flex; flex-direction: column; gap: 3px; }
  h3 { margin: 2px 0 0; font-size: 17px; font-weight: 600; letter-spacing: -0.01em; }
  p { margin: 0; }
  .note { margin-top: 6px; font-size: 12px; color: var(--text-2); padding: 8px 10px; border-radius: var(--radius-sm); background: var(--fill-1); border: 1px solid var(--line); }
  .candidates { display: flex; flex-direction: column; gap: 2px; min-height: 52px; }
  .searching { display: flex; align-items: center; gap: 8px; padding: 14px 4px; }
  .candidate { display: grid; grid-template-columns: 18px minmax(0, 1fr) auto; align-items: center; gap: 12px; padding: 9px 10px; border-radius: var(--radius-sm); border: 1px solid transparent; }
  .candidate:hover { background: var(--fill-1); }
  .candidate.selected { background: var(--fill-2); border-color: rgba(157,140,255,0.45); }
  .candidate input { position: absolute; opacity: 0; pointer-events: none; }
  .radio { width: 16px; height: 16px; border-radius: 50%; border: 1.5px solid rgba(255,255,255,0.4); display: grid; place-items: center; }
  .candidate.selected .radio { border-color: var(--accent); }
  .candidate.selected .radio::after { content: ''; width: 8px; height: 8px; border-radius: 50%; background: var(--accent); }
  .candidate:has(input:focus-visible) { box-shadow: 0 0 0 2px var(--accent); }
  .info { display: flex; flex-direction: column; min-width: 0; gap: 1px; }
  .title { font-weight: 500; }
  .sub { font-size: 12px; }
  .len { display: flex; flex-direction: column; align-items: flex-end; font-size: 12.5px; gap: 2px; }
  .delta { font-size: 11px; color: var(--text-3); }
  .delta.close { color: var(--ok); }
  .refine { display: flex; gap: 8px; }
  .refine .input { flex: 1; }
  .error { color: var(--danger); font-size: 12.5px; }
  footer { display: flex; align-items: center; justify-content: space-between; gap: 12px; flex-wrap: wrap; padding-top: 4px; border-top: 1px solid var(--line); padding-top: 14px; }
  .buttons { display: flex; gap: 8px; }
  .small { font-size: 12px; }
</style>
