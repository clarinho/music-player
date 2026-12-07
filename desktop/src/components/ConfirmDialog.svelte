<script lang="ts">
  import { ui } from '../lib/ui.svelte';
  import Modal from './Modal.svelte';
  let busy = $state(false);
  const c = $derived(ui.confirm!);
  async function run() {
    busy = true;
    try { await c.run(); } finally { busy = false; ui.closeConfirm(); }
  }
</script>

<Modal title={c.title} onclose={() => ui.closeConfirm()}>
  <p class="muted">{c.body}</p>
  <div class="row">
    <button class="btn ghost" onclick={() => ui.closeConfirm()}>Cancel</button>
    <button class="btn primary" class:danger-fill={c.danger} data-autofocus disabled={busy} onclick={run}>{c.action}</button>
  </div>
</Modal>

<style>
  p { margin: 0; line-height: 1.5; }
  .row { display: flex; justify-content: flex-end; gap: 8px; }
  .danger-fill { background: var(--danger); color: #1a0505; }
  .danger-fill:hover:not(:disabled) { background: #ff958e; }
</style>
