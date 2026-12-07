<script lang="ts">
  // Range input with a filled track. `oninput` fires while dragging; `onchange` on release.
  let { value, min = 0, max = 1, step = 0.01, label, disabled = false, oninput, onchange, onpointerdown }:
    { value: number; min?: number; max?: number; step?: number; label: string; disabled?: boolean;
      oninput?: (v: number) => void; onchange?: (v: number) => void; onpointerdown?: () => void } = $props();
  const percent = $derived(max > min ? ((value - min) / (max - min)) * 100 : 0);
</script>

<input
  class="range" type="range" {min} {max} {step} {value} {disabled} aria-label={label}
  style:--p={Math.max(0, Math.min(100, percent))}
  onpointerdown={() => onpointerdown?.()}
  oninput={e => oninput?.(Number(e.currentTarget.value))}
  onchange={e => onchange?.(Number(e.currentTarget.value))}
/>
