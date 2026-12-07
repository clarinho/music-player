<script lang="ts">
  import { app } from '../lib/app.svelte';
</script>

<div class="toasts" role="status" aria-live="polite">
  {#each app.toasts as toast (toast.id)}
    <div class="toast glass strong" class:error={toast.tone === 'error'}>{toast.text}</div>
  {/each}
</div>

<style>
  .toasts { position: fixed; left: 50%; bottom: 108px; transform: translateX(-50%); z-index: 80; display: flex; flex-direction: column; align-items: center; gap: 6px; pointer-events: none; }
  .toast { padding: 9px 14px; border-radius: 10px; font-size: 12.5px; max-width: min(520px, calc(100vw - 32px)); animation: in 0.16s ease-out; }
  .toast.error { color: #ffd2ce; border-color: rgba(255, 123, 114, 0.35); }
  @keyframes in { from { opacity: 0; transform: translateY(4px); } }
</style>
