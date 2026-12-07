<script lang="ts">
  import { Music2 } from 'lucide-svelte';
  let { src, size = 40, radius = 6, alt = '' }: { src: string | null | undefined; size?: number; radius?: number; alt?: string } = $props();
</script>

<div class="cover" style:width="{size}px" style:height="{size}px" style:border-radius="{radius}px">
  {#if src}
    <img {src} {alt} draggable="false" />
  {:else}
    <Music2 size={Math.max(14, Math.round(size * 0.34))} strokeWidth={1.5} />
  {/if}
</div>
