<script lang="ts">
  import PumpRun from './PumpRun.svelte'
  import { link, type LiveView } from './lib/link.svelte'

  const { live, connected }: { live: LiveView; connected: boolean } = $props()
  const calibrating = $derived(live.flags.includes('calibrating'))
  const pumping = $derived(live.pump !== 'off')
  const disabled = $derived(!connected || link.acting || calibrating || pumping)

  const POINTS = [
    {
      wet: true,
      name: 'Wet soil (100 %)',
      how: 'Water the plant thoroughly and wait until the pot has drained, an hour or so.',
    },
    {
      wet: false,
      name: 'Dry soil (0 %)',
      how: 'Wait until the soil in this pot is truly dry. This can take a week or more.',
    },
  ]
  const pointMv = (wet: boolean) => (wet ? live.wetMv : live.dryMv)
  const pointText = (wet: boolean) => {
    const mv = pointMv(wet)
    return mv === null ? 'Not set' : `${mv} mV`
  }

  /** The point being measured, or measured last, and the calibration before it. */
  let asked = $state<{ wet: boolean; before: number } | null>(null)
  let refused = $state<string | null>(null)
  /** Replacing a point needs a second click. */
  let confirming = $state<boolean | null>(null)
  const finished = $derived(asked !== null && live.calibration.number !== asked.before)

  async function take(wet: boolean) {
    if (pointMv(wet) !== null && confirming !== wet) {
      confirming = wet
      return
    }
    confirming = null
    refused = null
    asked = { wet, before: live.calibration.number }
    refused = await link.act({ do: 'calibrate', wet })
  }

  let measured = $state('')
  let flowRun = $state(false)
  let flowMessage = $state<{ text: string; error: boolean } | null>(null)
  const ml = $derived(Number(measured.trim().replace(',', '.')))
  const mlOk = $derived(measured.trim() !== '' && Math.round(ml) >= 10 && Math.round(ml) <= 500)

  async function runFlow() {
    flowMessage = null
    const error = await link.act({ do: 'flowRun' })
    if (error) flowMessage = { text: error, error: true }
    else flowRun = true
  }

  async function saveFlow(e: SubmitEvent) {
    e.preventDefault()
    if (!mlOk) return
    // The pump ran 10 s, so the ml are the flow rate in 0.1 ml/s.
    const flowDml = Math.round(ml)
    const error = await link.act({ do: 'settings', flowDml })
    if (error) {
      flowMessage = { text: error, error: true }
    } else {
      flowMessage = { text: `Saved: ${flowDml / 10} ml/s.`, error: false }
      flowRun = false
      measured = ''
    }
  }
</script>

<h2>Moisture sensor</h2>
<p class="muted">
  Canopy needs two points, both in the plant's own pot. Push the sensor in to its line and press the
  soil firmly around it. If you move the sensor later, take both points again.
</p>
<p>
  The sensor reads <strong>{live.millivolts === null ? 'nothing' : `${live.millivolts} mV`}</strong>
  now. Higher is drier.
</p>
{#each POINTS as p (p.wet)}
  <section>
    <h3>{p.name}</h3>
    <span class={{ muted: pointMv(p.wet) === null }}>{pointText(p.wet)}</span>
    <p class="muted">{p.how}</p>
    <div class="action">
      <button {disabled} onclick={() => take(p.wet)}>
        {confirming === p.wet
          ? `Yes, replace ${pointText(p.wet)}`
          : pointMv(p.wet) === null
            ? 'Measure now'
            : 'Measure again'}
      </button>
      {#if confirming === p.wet}
        <button onclick={() => (confirming = null)}>Keep it</button>
      {:else if asked?.wet === p.wet}
        {#if refused}
          <span class="error" role="alert">{refused}</span>
        {:else if !connected && !finished}
          <span class="error" role="alert">The connection was lost. Look at the value above.</span>
        {:else if !finished}
          <span role="status">Measuring for 10 seconds. Do not touch the pot…</span>
        {:else if live.calibration.refusal}
          <span class="error" role="alert">
            Not taken. {live.calibration.refusal}.
          </span>
        {:else}
          <span class="muted" role="status">
            Taken: {live.calibration.millivolts} mV. The readings differed by {live.calibration
              .spreadMv} mV.
          </span>
        {/if}
      {/if}
    </div>
  </section>
{/each}

<h2>Pump flow</h2>
<section>
  <h3>Flow rate</h3>
  <span>{live.flowDml / 10} ml/s</span>
  <p class="muted">
    Put the end of the tube into a measuring cup. The pump runs for 10 seconds, up to 500 ml. Then
    enter how much water came out.
  </p>
  {#if pumping}
    <div class="wide"><PumpRun {live} {connected} onstop={() => link.act({ do: 'stop' })} /></div>
  {:else}
    <form class="action" onsubmit={saveFlow}>
      <button type="button" {disabled} onclick={runFlow}>
        {flowRun ? 'Run it again' : 'Run the pump for 10 s'}
      </button>
      {#if flowRun}
        <label>
          Measured
          <input inputmode="decimal" autocomplete="off" bind:value={measured} />
          ml
        </label>
        <button class="main" disabled={disabled || !mlOk}>Save</button>
      {/if}
    </form>
    {#if flowRun && measured.trim() !== '' && !mlOk}
      <p class="error">From 10 to 500 ml.</p>
    {/if}
  {/if}
  {#if flowMessage}
    <p class={flowMessage.error ? 'error' : 'muted'} role="status">{flowMessage.text}</p>
  {/if}
</section>

<style>
  h3 {
    margin: 0;
    font-size: 14px;
    font-weight: 600;
  }

  section {
    display: grid;
    grid-template-columns: 1fr auto;
    gap: 8px;
    padding: 12px 14px;
    background: var(--card);
    border: 1px solid var(--line);
    border-radius: 8px;
  }

  section > p,
  .action,
  .wide {
    grid-column: 1 / -1;
  }

  .action {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 12px;
  }

  .wide {
    display: grid;
    gap: 8px;
  }
</style>
