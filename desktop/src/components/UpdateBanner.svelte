<script lang="ts">
  import { ArrowUpCircle, LoaderCircle, X } from 'lucide-svelte';
  import { appVersion, updates } from '../lib/updates.svelte';

  const tool = $derived(updates.ytDlp);
  const release = $derived(updates.appUpdate);
  const action = $derived(
    updates.updating ? 'Updating…'
    : (updates.ytDlpUpdate || updates.ytDlpMissing) && tool?.canUpdate ? (updates.ytDlpMissing ? 'Install yt-dlp' : release ? 'Update' : 'Update yt-dlp')
    : release ? 'Get update' : null
  );
</script>

<div class="banner glass strong" role="status">
  <ArrowUpCircle size={16} class="lead" />
  <div class="text">
    {#if release}
      <span><strong>Local Music {release.latest.replace(/^v/, '')}</strong> is available. You have {appVersion}.</span>
    {/if}
    {#if updates.ytDlpMissing}
      <span>yt-dlp isn’t installed, so links can’t be imported.{tool?.canUpdate ? ' The app can install a private copy.' : ''}</span>
    {:else if updates.ytDlpUpdate && tool}
      <span>yt-dlp {tool.installed} is out of date{tool.latest ? ` (${tool.latest} is current)` : ''}. Old versions often fail on YouTube downloads.</span>
    {/if}
    {#if updates.updating}
      <div class="progress" class:indeterminate={updates.progress === null}><span style:width={updates.progress !== null ? `${updates.progress * 100}%` : undefined}></span></div>
    {/if}
  </div>
  {#if action}
    <button class="btn small primary" onclick={() => updates.updateAll()} disabled={updates.updating}>
      {#if updates.updating}<LoaderCircle size={13} class="spin" />{/if}{action}
    </button>
  {/if}
  <button class="icon-btn small" aria-label="Dismiss" onclick={() => (updates.dismissed = true)} disabled={updates.updating}><X size={14} /></button>
</div>

<style>
  .banner { display: flex; align-items: center; gap: 12px; margin: 12px 14px 0 16px; padding: 9px 10px 9px 14px; border-radius: 12px; font-size: 13px; }
  .banner :global(.lead) { color: var(--accent); flex: none; }
  .text { flex: 1; min-width: 0; display: flex; flex-direction: column; gap: 3px; color: var(--text-2); }
  strong { color: var(--text); font-weight: 600; }
  .progress { margin-top: 3px; max-width: 320px; }
</style>
