<script lang="ts">
  import { Check, Copy, Pencil, RotateCcw, Trash2, X } from 'lucide-svelte';
  import { onMount } from 'svelte';
  import { app } from '../lib/app.svelte';
  import { trapFocus, ui } from '../lib/ui.svelte';
  import { visualizer as viz } from '../lib/visualizer/host.svelte';
  import type { ColorMode } from '../lib/visualizer/host.svelte';
  import Range from './Range.svelte';

  let { anchor }: { anchor?: HTMLElement } = $props();
  let panel = $state<HTMLElement>();

  const groups = ['Levels', 'Beats', 'Motion', 'Colour', 'Basics'];
  const grouped = $derived.by(() => {
    const map = new Map<string, [string, (typeof viz.tuning)[string]][]>();
    for (const entry of Object.entries(viz.tuning)) {
      const g = entry[1].group ?? 'Other';
      if (!map.has(g)) map.set(g, []);
      map.get(g)!.push(entry);
    }
    return [...map.entries()].sort((a, b) => (groups.indexOf(a[0]) + 99) % 99 - (groups.indexOf(b[0]) + 99) % 99);
  });
  const modes: ColorMode[] = ['white', 'solid', 'gradient', 'rainbow'];

  let saving = $state(false);
  // Live input meter: what the module is hearing right now.
  let level = $state({ bass: 0, energy: 0, beat: false });
  let beatAt = $state(0);
  let newName = $state('');
  let renaming = $state<string | null>(null);
  let renameTo = $state('');

  function close() { ui.visualizerOpen = false; anchor?.focus(); }

  onMount(() => {
    let raf = requestAnimationFrame(function tick(now) {
      const l = viz.level;
      level = { bass: l.bass, energy: l.energy, beat: l.beat };
      if (l.beat) beatAt = now;
      raf = requestAnimationFrame(tick);
    });
    const stopMeter = () => cancelAnimationFrame(raf);

    panel?.querySelector<HTMLElement>('button, input')?.focus();
    const down = (e: PointerEvent) => {
      const t = e.target as Node;
      if (panel && !panel.contains(t) && !anchor?.contains(t)) ui.visualizerOpen = false;
    };
    const key = (e: KeyboardEvent) => { if (e.key === 'Escape' && !ui.menu) { e.stopPropagation(); close(); } };
    window.addEventListener('pointerdown', down, true);
    window.addEventListener('keydown', key);
    return () => { stopMeter(); window.removeEventListener('pointerdown', down, true); window.removeEventListener('keydown', key); };
  });

  function save(event: SubmitEvent) {
    event.preventDefault();
    if (viz.savePreset(newName)) { saving = false; newName = ''; }
    else app.notify('Choose a name that isn’t already used', 'error');
  }
  function rename(event: SubmitEvent, from: string) {
    event.preventDefault();
    if (viz.renamePreset(from, renameTo)) renaming = null;
    else app.notify('Choose a name that isn’t already used', 'error');
  }
  async function copy() {
    try { await navigator.clipboard.writeText(viz.settingsJson()); app.notify('Settings copied'); }
    catch { app.notify('Clipboard unavailable', 'error'); }
  }
  const fmt = (v: number, step: number) => (step >= 1 ? String(Math.round(v)) : v.toFixed(step >= 0.1 ? 1 : 2));
</script>

<div class="menu glass strong" role="dialog" aria-modal="false" aria-label="Visualizer" bind:this={panel} use:trapFocus>
  <header>
    <h2>Visualizer</h2>
    <button class="switch" role="switch" aria-checked={viz.enabled} aria-label="Show visualizer" onclick={() => viz.setEnabled(!viz.enabled)}></button>
    <button class="icon-btn small" aria-label="Close" onclick={close}><X size={15} /></button>
  </header>

  <div class="scroll">
    <section>
      <div class="slider">
        <span class="name">Panel opacity</span>
        <Range label="Panel opacity" value={viz.panelOpacity} min={0.15} max={0.9} step={0.05} oninput={v => viz.setPanelOpacity(v)} />
        <span class="value num">{Math.round(viz.panelOpacity * 100)}%</span>
      </div>
      <p class="hint">Lower shows more of the visualizer behind the library.</p>
    </section>
    <div class:disabled={!viz.enabled}>
    <section>
      <h3 class="label">Shape</h3>
      <div class="segmented" role="group" aria-label="Shape">
        {#each viz.shapes as shape (shape)}
          <button aria-pressed={viz.shape === shape} onclick={() => viz.setShape(shape)}>{shape === 'note' ? 'Notes' : shape}</button>
        {/each}
      </div>
    </section>

    <section>
      <h3 class="label">Colour</h3>
      <div class="segmented" role="group" aria-label="Colour">
        {#each modes as mode (mode)}
          <button aria-pressed={viz.colors.mode === mode} onclick={() => viz.setColors({ mode })}>{#if mode === 'rainbow'}<span class="rb" aria-hidden="true"></span>{/if}{mode}</button>
        {/each}
      </div>
      {#if viz.colors.mode === 'solid' || viz.colors.mode === 'gradient'}
        <div class="colors">
          <label><input type="color" value={viz.colors.color} oninput={e => viz.setColors({ color: e.currentTarget.value })} /> <span class="num">{viz.colors.color}</span></label>
          {#if viz.colors.mode === 'gradient'}
            <label><input type="color" value={viz.colors.color2} oninput={e => viz.setColors({ color2: e.currentTarget.value })} /> <span class="num">{viz.colors.color2}</span></label>
          {/if}
        </div>
      {/if}
      <label class="check"><input type="checkbox" checked={viz.autoShape} onchange={e => viz.setAutoShape(e.currentTarget.checked)} /> Change shape on big beats</label>
    </section>

    <section>
      <h3 class="label">Presets</h3>
      <div class="meter" aria-hidden="true" title="What the visualizer hears. Flat while paused or silent.">
        <span>Bass</span><span class="track"><span style:width="{Math.min(1, level.bass) * 100}%"></span></span>
        <span>Energy</span><span class="track"><span style:width="{Math.min(1, level.energy) * 100}%"></span></span>
        <span class="beat" class:on={performance.now() - beatAt < 150 || level.beat}>Beat</span>
      </div>
      <div class="presets">
        {#each Object.keys(viz.presets) as name (name)}
          <button class="chip" aria-pressed={viz.preset === name} onclick={() => viz.applyPreset(name)}>{name}</button>
        {/each}
        {#if viz.preset === 'Custom'}<span class="chip custom" aria-current="true">Custom</span>{/if}
      </div>
      {#if Object.keys(viz.userPresets).length}
        <ul class="mine">
          {#each Object.keys(viz.userPresets) as name (name)}
            <li class:active={viz.preset === name}>
              {#if renaming === name}
                <form onsubmit={e => rename(e, name)}>
                  <input class="input" bind:value={renameTo} maxlength="40" aria-label="New name for {name}" />
                  <button class="icon-btn small" aria-label="Save name"><Check size={14} /></button>
                  <button type="button" class="icon-btn small" aria-label="Cancel rename" onclick={() => (renaming = null)}><X size={14} /></button>
                </form>
              {:else}
                <button class="apply truncate" onclick={() => viz.applyPreset(name)}>{name}</button>
                <button class="icon-btn small" aria-label="Rename {name}" onclick={() => { renaming = name; renameTo = name; }}><Pencil size={13} /></button>
                <button class="icon-btn small" aria-label="Delete {name}" onclick={() => viz.deletePreset(name)}><Trash2 size={13} /></button>
              {/if}
            </li>
          {/each}
        </ul>
      {/if}
      {#if saving}
        <form class="save" onsubmit={save}>
          <!-- svelte-ignore a11y_autofocus -->
          <input class="input" bind:value={newName} placeholder="Preset name" maxlength="40" aria-label="Preset name" autofocus />
          <button class="btn small primary" disabled={!newName.trim()}>Save</button>
          <button type="button" class="btn small ghost" onclick={() => (saving = false)}>Cancel</button>
        </form>
      {:else}
        <button class="btn small ghost add" onclick={() => (saving = true)}>Save as preset…</button>
      {/if}
    </section>

    <section>
      <h3 class="label">Music reaction</h3>
      {#each grouped as [group, entries] (group)}
        <h4>{group}</h4>
        {#each entries as [key, spec] (key)}
          {@const value = key === 'count' && !viz.options.count ? (Math.min(innerWidth, innerHeight) < 600 ? 4500 : 9000) : viz.options[key]}
          <div class="slider">
            <span class="name">{spec.label}</span>
            <Range label={spec.label} {value} min={spec.min} max={spec.max} step={spec.step}
              oninput={v => { if (!spec.release) viz.setOption(key, v); }}
              onchange={v => { if (spec.release) viz.setOption(key, v); }} />
            <span class="value num">{key === 'count' && !viz.options.count ? 'Auto' : fmt(value, spec.step)}</span>
          </div>
        {/each}
      {/each}
    </section>
    </div>
  </div>

  <footer>
    <button class="btn small ghost" onclick={() => viz.reset()}><RotateCcw size={13} /> Reset</button>
    <button class="btn small ghost" onclick={copy}><Copy size={13} /> Copy settings</button>
  </footer>
</div>

<style>
  .menu { position: fixed; right: 12px; bottom: 104px; width: 340px; max-height: calc(100vh - 124px); display: flex; flex-direction: column; z-index: 40; }
  header { display: flex; align-items: center; gap: 10px; padding: 12px 10px 10px 16px; border-bottom: 1px solid var(--line); }
  h2 { margin: 0; font-size: 14px; font-weight: 600; flex: 1; }
  .scroll { overflow-y: auto; padding: 6px 16px 10px; overscroll-behavior: contain; }
  .disabled { opacity: 0.45; }
  .hint { margin: 0; font-size: 12px; color: var(--text-3); }
  section { padding: 10px 0; display: flex; flex-direction: column; gap: 8px; }
  section + section { border-top: 1px solid var(--line); }
  h3 { margin: 0; }
  h4 { margin: 8px 0 0; font-size: 12px; font-weight: 600; color: var(--text-2); }
  .colors { display: flex; gap: 14px; }
  .check { display: flex; align-items: center; gap: 8px; font-size: 13px; color: var(--text-2); }
  .check input { width: 16px; height: 16px; margin: 0; accent-color: var(--accent); }
  .rb { display: inline-block; width: 10px; height: 10px; margin-right: 6px; border-radius: 50%; vertical-align: -1px; background: conic-gradient(#f44, #fb3, #4e6, #3cf, #86f, #f4c, #f44); }
  .colors label { display: flex; align-items: center; gap: 8px; font-size: 12px; color: var(--text-2); }
  input[type='color'] { width: 26px; height: 26px; padding: 0; border: 1px solid var(--glass-border); border-radius: 6px; background: none; }
  input[type='color']::-webkit-color-swatch-wrapper { padding: 2px; }
  input[type='color']::-webkit-color-swatch { border: 0; border-radius: 4px; }
  .presets { display: flex; flex-wrap: wrap; gap: 6px; }
  .meter { display: grid; grid-template-columns: auto 1fr auto 1fr auto; align-items: center; gap: 6px 8px; font-size: 11.5px; color: var(--text-3); }
  .track { height: 4px; border-radius: 4px; background: rgba(255,255,255,0.12); overflow: hidden; }
  .track > span { display: block; height: 100%; background: var(--accent); }
  .beat { padding: 1px 7px; border-radius: 9px; border: 1px solid rgba(255,255,255,0.18); }
  .beat.on { background: var(--accent); border-color: var(--accent); color: var(--ink); }
  .chip { height: 30px; padding: 0 11px; border-radius: var(--radius-sm); border: 1px solid rgba(255,255,255,0.18); background: var(--fill-1); color: var(--text); font-size: 13px; font-weight: 600; display: inline-flex; align-items: center; }
  .chip:hover { color: var(--text); background: var(--fill-2); }
  .chip[aria-pressed='true'], .chip.custom { background: var(--text); color: var(--ink); border-color: var(--text); }
  .mine { list-style: none; margin: 2px 0 0; padding: 0; display: flex; flex-direction: column; gap: 1px; }
  .mine li { display: flex; align-items: center; gap: 2px; border-radius: var(--radius-sm); padding-left: 2px; }
  .mine li.active { background: var(--fill-2); }
  .mine form, .save { display: flex; gap: 6px; align-items: center; flex: 1; }
  .mine .input, .save .input { flex: 1; height: 28px; }
  .apply { flex: 1; border: 0; background: none; text-align: left; padding: 5px 8px; font-size: 12.5px; }
  .add { align-self: flex-start; padding-left: 0; }
  .slider { display: grid; grid-template-columns: 104px minmax(0, 1fr) 40px; align-items: center; gap: 10px; min-height: 26px; }
  .name { font-size: 12px; color: var(--text-2); }
  .value { font-size: 11.5px; color: var(--text-3); text-align: right; }
  footer { display: flex; justify-content: space-between; padding: 8px 10px; border-top: 1px solid var(--line); }
  @media (max-width: 600px) {
    .menu { left: 0; right: 0; bottom: 0; width: auto; max-height: 75vh; border-radius: var(--radius) var(--radius) 0 0; }
  }
</style>
