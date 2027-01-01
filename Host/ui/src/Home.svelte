<script lang="ts">
  // The daily controls. The AC joins them in task 7.5.
  import { invoke } from '@tauri-apps/api/core'
  import Gauge from './Gauge.svelte'
  import Notice from './Notice.svelte'
  import Offline from './Offline.svelte'
  import PumpRun from './PumpRun.svelte'
  import { when } from './lib/log'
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

  let error = $state<string | null>(null)
  async function act(action: Action) {
    error = null
    error = await link.act(action)
  }
</script>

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

<div class="switch-row">
  <span id="automatic">Automatic watering</span>
  <button
    class="switch"
    role="switch"
    aria-checked={live.automatic}
    aria-labelledby="automatic"
    {disabled}
    onclick={() => act({ do: 'automatic', on: !live.automatic })}
  >
    <span></span>
  </button>
</div>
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

  .switch-row {
    display: flex;
    align-items: center;
    justify-content: space-between;
  }

  .switch {
    width: 44px;
    height: 24px;
    padding: 3px;
    display: flex;
    background: var(--off);
    border: 0;
    border-radius: 12px;
  }

  .switch span {
    width: 18px;
    height: 18px;
    background: #ffffff;
    border-radius: 9px;
    transition: transform 0.12s;
  }

  .switch[aria-checked='true'] {
    background: var(--green);
  }

  .switch[aria-checked='true'] span {
    transform: translateX(20px);
  }

  footer {
    margin-top: auto;
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 10px;
  }
</style>
