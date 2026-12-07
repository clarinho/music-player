<script lang="ts">
  import type { Snippet } from 'svelte';
  import { onMount } from 'svelte';
  import { trapFocus } from '../lib/ui.svelte';

  let { title, onclose, children, width = 420 }: { title: string; onclose: () => void; children: Snippet; width?: number } = $props();
  let node = $state<HTMLElement>();

  onMount(() => {
    const focusable = node?.querySelector<HTMLElement>('[data-autofocus], input, button.primary, button');
    focusable?.focus();
  });
</script>

<div class="backdrop" role="presentation" onpointerdown={e => { if (e.target === e.currentTarget) onclose(); }}>
  <div class="modal glass strong" role="dialog" tabindex="-1" aria-modal="true" aria-label={title} style:width="min({width}px, calc(100vw - 32px))"
    bind:this={node} use:trapFocus onkeydown={e => { if (e.key === 'Escape') { e.stopPropagation(); onclose(); } }}>
    <h2>{title}</h2>
    {@render children()}
  </div>
</div>

<style>
  .backdrop { position: fixed; inset: 0; z-index: 70; display: grid; place-items: center; background: rgba(0, 0, 0, 0.45); animation: fade 0.12s ease-out; }
  .modal { padding: 20px; display: flex; flex-direction: column; gap: 14px; max-height: calc(100vh - 40px); overflow-y: auto; animation: rise 0.14s ease-out; }
  h2 { margin: 0; font-size: 16px; font-weight: 600; }
  @keyframes fade { from { opacity: 0; } }
  @keyframes rise { from { opacity: 0; transform: translateY(6px) scale(0.99); } }
</style>
