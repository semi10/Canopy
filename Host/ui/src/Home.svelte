<script lang="ts">
  // The daily controls. The AC joins them in task 7.5.
  import Gauge from './Gauge.svelte'
  import Notice from './Notice.svelte'
  import { link, type Blocker, type LinkView, type LiveView } from './lib/link.svelte'

  const { view, live }: { view: LinkView; live: LiveView } = $props()

  const connected = $derived(view.phase === 'connected')
  const disabled = $derived(!connected || link.acting)
  const has = $derived(new Set(live.flags))

  /** `s` seconds after the values arrived, as a time of day. */
  const clock = (s: number) =>
    new Date(live.at + s * 1000).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' })
  const from = $derived(
    new Date(live.at).toLocaleString([], { weekday: 'long', hour: '2-digit', minute: '2-digit' }),
  )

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

  // The C6 sends no status while the pump runs, so its time is counted here.
  const running = $derived(live.pump !== 'off')
  let now = $state(Date.now())
  $effect(() => {
    if (!running || !connected) return
    now = Date.now()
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

{#if !connected}
  <p class="offline" role="status">
    <strong>{view.phase === 'connecting' ? 'Connecting…' : 'Not connected.'}</strong>
    Last values: {from}.
    {#if view.problem}{view.problem}.{/if}
  </p>
{/if}

{#if has.has('fault')}
  <Notice
    urgent
    title="Watering did not work"
    button="I have checked it"
    {disabled}
    onclick={() => link.act({ do: 'acknowledge' })}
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
    onclick={() => link.act({ do: 'clearSettingsReset' })}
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
    onclick={() => link.act({ do: 'automatic', on: !live.automatic })}
  >
    <span></span>
  </button>
</div>
{#if waiting.length > 0}
  <p class="muted">On, but it cannot water yet: {waiting.join(', ')}.</p>
{/if}

{#if running}
  <div class="run">
    <span role="status">{live.pump === 'automatic' ? 'Watering automatically' : 'Watering'}</span>
    {#if connected}<span class="muted">{secondsLeft} s left</span>{/if}
  </div>
  <progress value={connected ? progress : 0} aria-label="Watering"></progress>
  <button class="big stop" disabled={!connected} onclick={() => link.act({ do: 'stop' })}>
    Stop watering
  </button>
{:else}
  <button
    class="big main"
    disabled={disabled || live.amountMl === null}
    onclick={() => link.act({ do: 'water' })}
  >
    {live.amountMl === null ? 'Water' : `Water ${live.amountMl} ml`}
  </button>
  {#if live.amountMl === null}
    <p class="muted">Set the watering amount first.</p>
  {/if}
{/if}

{#if link.actError}
  <p class="error" role="alert">{link.actError}</p>
{/if}

<style>
  .offline {
    padding: 8px 12px;
    background: var(--line);
    border-radius: 8px;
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

  .switch-row,
  .run {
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

  .big {
    height: 44px;
    font-size: 15px;
    border-radius: 8px;
  }

  .stop {
    color: var(--critical);
    border-color: var(--critical);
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
