<script lang="ts">
  import type { LinkView, LiveView } from './lib/link.svelte'

  const { view, live }: { view: LinkView; live: LiveView } = $props()
  const from = $derived(
    new Date(live.at).toLocaleString([], { weekday: 'long', hour: '2-digit', minute: '2-digit' }),
  )
</script>

{#if view.phase !== 'connected'}
  <p role="status">
    <strong>{view.phase === 'connecting' ? 'Connecting…' : 'Not connected.'}</strong>
    Last values: {from}.
    {#if view.problem}{view.problem}.{/if}
  </p>
{/if}

<style>
  p {
    padding: 8px 12px;
    background: var(--line);
    border-radius: 8px;
  }
</style>
