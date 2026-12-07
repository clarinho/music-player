<script lang="ts">
  import { ChevronLeft, ChevronRight } from 'lucide-svelte';
  import { tick } from 'svelte';
  import { ui, type MenuItem } from '../lib/ui.svelte';

  let node = $state<HTMLElement>();
  let left = $state(0);
  let top = $state(0);

  const menu = $derived(ui.menu);

  // Place within the viewport once measured; focus the first item.
  $effect(() => {
    if (!menu) return;
    void menu.items;
    void tick().then(() => {
      if (!node) return;
      const r = node.getBoundingClientRect();
      left = Math.max(8, Math.min(menu.x, window.innerWidth - r.width - 8));
      top = menu.y + r.height > window.innerHeight - 8 ? Math.max(8, menu.y - r.height) : menu.y;
      node.querySelector<HTMLElement>('[role="menuitem"]:not(:disabled)')?.focus();
    });
  });

  $effect(() => {
    if (!menu) return;
    const down = (e: PointerEvent) => { if (node && !node.contains(e.target as Node)) ui.menu = null; };
    const blur = () => (ui.menu = null);
    window.addEventListener('pointerdown', down, true);
    window.addEventListener('blur', blur);
    window.addEventListener('resize', blur);
    return () => { window.removeEventListener('pointerdown', down, true); window.removeEventListener('blur', blur); window.removeEventListener('resize', blur); };
  });

  function choose(item: MenuItem) {
    if (item.disabled) return;
    if (item.items && menu) {
      menu.stack = [...menu.stack, menu.items];
      menu.items = item.items();
      return;
    }
    ui.closeMenu();
    item.action?.();
  }
  function back() {
    if (!menu?.stack.length) return;
    menu.items = menu.stack[menu.stack.length - 1];
    menu.stack = menu.stack.slice(0, -1);
  }
  function key(event: KeyboardEvent) {
    const items = [...(node?.querySelectorAll<HTMLElement>('[role="menuitem"]:not(:disabled)') ?? [])];
    const i = items.indexOf(document.activeElement as HTMLElement);
    if (event.key === 'ArrowDown') { event.preventDefault(); items[(i + 1) % items.length]?.focus(); }
    else if (event.key === 'ArrowUp') { event.preventDefault(); items[(i - 1 + items.length) % items.length]?.focus(); }
    else if (event.key === 'Home') { event.preventDefault(); items[0]?.focus(); }
    else if (event.key === 'End') { event.preventDefault(); items[items.length - 1]?.focus(); }
    else if (event.key === 'Escape') { event.preventDefault(); event.stopPropagation(); ui.closeMenu(); }
    else if (event.key === 'ArrowLeft' && menu?.stack.length) { event.preventDefault(); back(); }
    else if (event.key === 'Tab') { event.preventDefault(); }
  }
</script>

{#if menu}
  <div class="menu glass strong" role="menu" tabindex="-1" bind:this={node} style:left="{left}px" style:top="{top}px" onkeydown={key} oncontextmenu={e => e.preventDefault()}>
    {#if menu.stack.length}
      <button class="item back" role="menuitem" onclick={back}><ChevronLeft size={15} /> Back</button>
      <div class="sep" role="separator"></div>
    {/if}
    {#each menu.items as item, i (i)}
      {#if item.separator}
        <div class="sep" role="separator"></div>
      {:else}
        <button class="item" class:danger={item.danger} role="menuitem" disabled={item.disabled} aria-haspopup={item.items ? 'menu' : undefined} onclick={() => choose(item)}>
          <span class="icon">{#if item.icon}<item.icon size={15} strokeWidth={1.75} />{/if}</span>
          <span class="truncate">{item.label}</span>
          {#if item.items}<ChevronRight size={14} class="faint" style="margin-left:auto" />{/if}
        </button>
      {/if}
    {/each}
  </div>
{/if}

<style>
  .menu { position: fixed; z-index: 60; min-width: 210px; max-width: 280px; max-height: min(420px, calc(100vh - 16px)); overflow-y: auto; padding: 5px; border-radius: 11px; }
  .item { display: flex; align-items: center; gap: 10px; width: 100%; height: 32px; padding: 0 10px 0 8px; border: 0; border-radius: 7px; background: transparent; text-align: left; font-size: 13px; }
  .item:hover:not(:disabled), .item:focus-visible { background: var(--fill-3); outline: none; }
  .item:disabled { opacity: 0.4; }
  .item.danger { color: var(--danger); }
  .icon { width: 16px; display: grid; place-items: center; color: var(--text-2); flex: none; }
  .danger .icon { color: inherit; }
  .back { color: var(--text-2); gap: 6px; }
  .sep { height: 1px; margin: 4px 6px; background: var(--line); }
</style>
