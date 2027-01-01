<script lang="ts">
  // The daily controls. The AC joins them in task 7.5.
  import { invoke } from '@tauri-apps/api/core'
  import Gauge from './Gauge.svelte'
  import Notice from './Notice.svelte'
  import Offline from './Offline.svelte'
  import PumpRun from './PumpRun.svelte'
  import Switch from './Switch.svelte'
  import { when } from './lib/log'
  import { Startup } from './lib/startup.svelte'
  import { link, type Action, type Blocker, type LinkView, type LiveView } from './lib/link.svelte'

  const { view, live }: { view: LinkView; live: LiveView } = $props()

  const connected = $derived(view.phase === 'connected')
  const disabled = $derived(!connected || link.acting)
  const has = $derived(new Set(live.flags))

  /** `s` seconds after the values arrived, as a time of day. */
  const clock = (s: number) =>
    new Date(live.at + s * 1000).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' })

  // From this computer's copy of the log, so it changes with that.
  let watered = $state<number | null>(null)
  $effect(() => {
    if (view.logNewest > 0)
      invoke<number | null>('last_watered').then(
        (at) => (watered = at),
        () => (watered = null),
      )
  })

  const noValue = $derived(
    has.has('outOfRange')
      ? 'Sensor not connected?'
      : has.has('noReading')
        ? 'No reading'
        : has.has('notCalibrated')
          ? 'Not calibrated yet'
          : 'No value yet',
  )

  // The others show elsewhere. A used-up daily limit is normal while the soil is moist;
  // once it is dry, there is the notice.
  const REASONS: Partial<Record<Blocker, string>> = {
    noAmount: 'the watering amount is not set',
    notCalibrated: 'the sensor is not calibrated',
    outOfRange: 'the sensor gives no usable reading',
  }
  const waiting = $derived(
    live.automatic ? live.blockers.map((b) => REASONS[b]).filter((r) => r !== undefined) : [],
  )

  const startup = new Startup()

  let error = $state<string | null>(null)
  async function act(action: Action) {
    error = null
    error = await link.act(action)
  }
</script>

<svelte:window onfocus={() => startup.load()} />

<Offline {view} {live} />

{#if has.has('fault')}
  <Notice
    urgent
    title="Watering did not work"
    button="I have checked it"
    {disabled}
    onclick={() => act({ do: 'acknowledge' })}
  >
    Check the water tank, the tube and the sensor. Automatic watering waits until you confirm.
  </Notice>
{/if}
{#if has.has('limitWarning')}
  <Notice title="The soil is dry again">
    Today's waterings are used up. Canopy waters again as soon as the daily limit allows.
  </Notice>
{/if}
{#if has.has('settingsReset')}
  <Notice
    title="Canopy has no settings"
    button="OK"
    {disabled}
    onclick={() => act({ do: 'clearSettingsReset' })}
  >
    It is new, or its settings were lost. Set the watering amount and calibrate the sensor.
  </Notice>
{/if}
{#if has.has('logUnavailable')}
  <Notice title="The log does not work">
    Canopy cannot open its log, so nothing is recorded. Watering still works.
  </Notice>
{/if}

{#if startup.ask}
  <section>
    <h2>Start Canopy with Windows?</h2>
    <p>It then tells you when a watering did not work. You can change this in Settings.</p>
    <div>
      <button class="main" disabled={startup.busy} onclick={() => startup.set(true)}>Yes</button>
      <button disabled={startup.busy} onclick={() => startup.set(false)}>No</button>
    </div>
    {#if startup.error}<p class="error" role="alert">{startup.error}</p>{/if}
  </section>
{/if}

<div class={['values', { old: !connected }]}>
  <Gauge percent={live.percent} critical={live.critical} />
  <ul class="muted">
    {#if live.percent === null}<li><strong>{noValue}</strong></li>{/if}
    <li>Critical level {live.critical} %</li>
    {#if connected}
      {#if live.checkS !== null}
        <li>Check at {clock(live.checkS)}</li>
      {:else}
        <li>Next reading {clock(live.nextHourlyS)}</li>
      {/if}
    {/if}
    {#if watered !== null}<li>Watered {when(watered)}</li>{/if}
    {#if live.millivolts !== null}<li>Sensor {live.millivolts} mV</li>{/if}
  </ul>
</div>

<Switch
  label="Automatic watering"
  on={live.automatic}
  {disabled}
  onclick={() => act({ do: 'automatic', on: !live.automatic })}
/>
{#if waiting.length > 0}
  <p class="muted">On, but it cannot water yet: {waiting.join(', ')}.</p>
{/if}

{#if live.pump !== 'off'}
  <PumpRun {live} {connected} onstop={() => act({ do: 'stop' })} />
{:else}
  <button
    class="big main"
    disabled={disabled || live.amountMl === null}
    onclick={() => act({ do: 'water' })}
  >
    {live.amountMl === null ? 'Water' : `Water ${live.amountMl} ml`}
  </button>
  {#if live.amountMl === null}
    <p class="muted">Set the watering amount first.</p>
  {/if}
{/if}

{#if error}
  <p class="error" role="alert">{error}</p>
{/if}

<footer>
  <button onclick={() => invoke('open_window', { tab: 'log' })}>Log</button>
  <button onclick={() => invoke('open_window', { tab: 'settings' })}>Settings</button>
</footer>

<style>
  section {
    display: grid;
    gap: 6px;
    padding: 12px 14px;
    background: var(--card);
    border: 1px solid var(--line);
    border-radius: 8px;
  }

  h2 {
    margin: 0;
    font-size: 14px;
    font-weight: 600;
  }

  section div {
    display: flex;
    gap: 10px;
    margin-top: 4px;
  }

  .values {
    display: flex;
    align-items: center;
    gap: 22px;
  }

  .old {
    filter: grayscale(1);
    opacity: 0.6;
  }

  ul {
    margin: 0;
    padding: 0;
    list-style: none;
    display: grid;
    gap: 4px;
  }

  footer {
    margin-top: auto;
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 10px;
  }
</style>
