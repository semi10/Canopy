<script lang="ts">
  // A first version: the popup's controls come in task 7.4.
  import type { LinkView, LiveView } from './lib/link.svelte'

  const { view, live }: { view: LinkView; live: LiveView } = $props()
  const connected = $derived(view.phase === 'connected')
  const time = $derived(
    new Date(live.at).toLocaleString([], { weekday: 'short', hour: '2-digit', minute: '2-digit' }),
  )
</script>

<h1 role="status">{connected ? 'Connected' : 'Not connected'}</h1>
{#if !connected}
  <p class="muted">Looking for Canopy. These are the last values, from {time}.</p>
  {#if view.problem}
    <p class="error">{view.problem}.</p>
  {/if}
{/if}
<dl class={{ old: !connected }}>
  <dt>Soil moisture</dt>
  <dd>{live.percent === null ? 'No value yet' : `${live.percent} %`}</dd>
  <dt>Sensor</dt>
  <dd>{live.millivolts === null ? 'No reading' : `${live.millivolts} mV`}</dd>
  <dt>Log records</dt>
  <dd>{view.logNewest}</dd>
</dl>

<style>
  dl {
    margin: 0;
    padding: 14px 16px;
    display: grid;
    grid-template-columns: 1fr auto;
    gap: 10px;
    background: var(--card);
    border: 1px solid var(--line);
    border-radius: 8px;
  }

  .old {
    opacity: 0.6;
  }

  dt {
    color: var(--muted);
  }

  dd {
    text-align: right;
    margin: 0;
    font-weight: 600;
  }
</style>
