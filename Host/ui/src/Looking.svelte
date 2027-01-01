<script lang="ts">
  import { link, type LinkView } from './lib/link.svelte'

  const { view }: { view: LinkView } = $props()
  const connecting = $derived(view.phase === 'connecting')
</script>

<h1 role="status">{connecting ? 'Connecting to Canopy…' : 'Looking for Canopy…'}</h1>
{#if !connecting}
  <p class="muted">
    Check that the Canopy box by the plant has power and that this computer is in the same room.
  </p>
  {#if view.problem}
    <p class="error" role="alert">{view.problem}.</p>
  {/if}
  <div><button onclick={() => link.retry()}>Search now</button></div>
{/if}
