<script lang="ts">
  import type { LiveView } from './lib/link.svelte'

  const { live, connected, onstop }: { live: LiveView; connected: boolean; onstop: () => void } =
    $props()

  // The C6 sends no status while the pump runs, so its time is counted here.
  let now = $state(Date.now())
  $effect(() => {
    if (!connected) return
    const timer = setInterval(() => (now = Date.now()), 200)
    return () => clearInterval(timer)
  })
  const progress = $derived(
    live.pumpPlannedMs === 0
      ? 0
      : Math.min(1, Math.max(0, (live.pumpElapsedMs + now - live.at) / live.pumpPlannedMs)),
  )
  const secondsLeft = $derived(Math.ceil(((1 - progress) * live.pumpPlannedMs) / 1000))
</script>

<div>
  <span role="status">
    {live.pump === 'automatic'
      ? 'Watering automatically'
      : live.pump === 'manual'
        ? 'Watering'
        : 'The pump is running'}
  </span>
  {#if connected}<span class="muted">{secondsLeft} s left</span>{/if}
</div>
<progress value={connected ? progress : 0} aria-label="Pump"></progress>
<button class="big stop" disabled={!connected} onclick={onstop}>
  {live.pump === 'other' ? 'Stop the pump' : 'Stop watering'}
</button>

<style>
  div {
    display: flex;
    justify-content: space-between;
  }

  progress {
    width: 100%;
    height: 8px;
    appearance: none;
    border: 0;
    border-radius: 4px;
    overflow: hidden;
    background: var(--line);
  }

  progress::-webkit-progress-bar {
    background: var(--line);
  }

  progress::-webkit-progress-value {
    background: var(--blue);
  }
</style>
