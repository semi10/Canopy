<script lang="ts">
  // Soil moisture over time, with the waterings. The list below it has the same values.
  import { dates, points, runs, scale, thin } from './lib/chart'
  import { when, type Entry } from './lib/log'

  const {
    entries,
    from,
    to,
    critical,
    calibrated,
  }: {
    entries: Entry[]
    from: number
    to: number
    critical: number | null
    calibrated: boolean
  } = $props()

  let width = $state(0)
  const HEIGHT = 200
  const LEFT = 44
  const RIGHT = 8
  const TOP = 8
  const BOTTOM = 24

  const all = $derived(points(entries, calibrated))
  const limit = $derived(all.unit === '%' ? critical : null)
  const axis = $derived(
    scale(
      all.points.map((p) => p.value).concat(limit ?? []),
      all.unit,
    ),
  )
  const plot = $derived(Math.max(width - LEFT - RIGHT, 1))
  const x = (at: number) => LEFT + ((at - from) / (to - from)) * plot
  // The sensor's voltage falls as the soil gets wetter: wet is always at the top.
  const y = (value: number) => {
    const part = (value - axis.low) / (axis.high - axis.low)
    return TOP + (all.unit === '%' ? 1 - part : part) * (HEIGHT - TOP - BOTTOM)
  }

  const perPixel = $derived((to - from) / plot)
  const line = $derived(
    runs(thin(all.points, 2 * perPixel), 2 * perPixel)
      // The zero-length start makes a reading on its own show as a dot.
      .map((run) => run.map((p, i) => `${i ? 'L' : 'M'}${x(p.at)} ${y(p.value)}${i ? '' : 'h0'}`).join(''))
      .join(''),
  )

  const nearest = (at: number) =>
    all.points.reduce((a, b) => (Math.abs(b.at - at) < Math.abs(a.at - at) ? b : a))
  const waterings = $derived(
    entries.flatMap((e) =>
      e.kind === 'watering' && e.at !== null ? [{ at: e.at, value: nearest(e.at).value }] : [],
    ),
  )

  let pointer = $state<number | null>(null)
  const shown = $derived(
    pointer === null ? all.points.at(-1) : nearest(from + ((pointer - LEFT) / plot) * (to - from)),
  )
</script>

<div bind:clientWidth={width}>
  {#if all.points.length === 0}
    <p class="muted">No moisture readings in this time.</p>
  {:else}
    <p class="muted">
      {#if shown}{when(shown.at)}: <strong>{shown.value} {all.unit}</strong>{/if}
      {#if all.unit === 'mV'}<span>Lower is wetter. In % once both calibration points are set.</span>{/if}
    </p>
    <svg
      {width}
      height={HEIGHT}
      role="img"
      aria-label="Soil moisture over time. The list below has the values."
      onpointermove={(e) => (pointer = e.offsetX)}
      onpointerleave={() => (pointer = null)}
    >
      {#each axis.ticks as tick (tick)}
        <path class="grid" d="M{LEFT} {y(tick)}H{width - RIGHT}" />
        <text x={LEFT - 6} y={y(tick) + 4} text-anchor="end">{tick}</text>
      {/each}
      {#each dates(from, to, plot / 62) as date (date.at)}
        <path class="grid" d="M{x(date.at)} {HEIGHT - BOTTOM}v5" />
        {#if x(date.at) < width - 22}
          <text x={x(date.at)} y={HEIGHT - 5} text-anchor="middle">{date.label}</text>
        {/if}
      {/each}
      {#if limit !== null}
        <path class="critical" d="M{LEFT} {y(limit)}H{width - RIGHT}" />
        <text class="critical" x={LEFT + 6} y={y(limit) + 15}>Critical {limit} %</text>
      {/if}
      <path class="line" d={line} />
      {#if pointer !== null && shown}
        <path class="cross" d="M{x(shown.at)} {TOP}V{HEIGHT - BOTTOM}" />
        <circle class="now" cx={x(shown.at)} cy={y(shown.value)} r="4" />
      {/if}
      {#each waterings as w, i (i)}
        <circle class="watering" cx={x(w.at)} cy={y(w.value)} r="5" />
      {/each}
    </svg>
    {#if waterings.length > 0}
      <p class="muted key"><svg width="12" height="12"><circle class="watering" cx="6" cy="6" r="5" /></svg> Watered</p>
    {/if}
  {/if}
</div>

<style>
  svg {
    display: block;
  }

  p {
    display: flex;
    flex-wrap: wrap;
    gap: 2px 6px;
    margin-bottom: 6px;
  }

  p span {
    margin-left: auto;
  }

  .key {
    align-items: center;
    margin: 0;
  }

  text {
    fill: var(--muted);
    font-size: 12px;
  }

  path {
    fill: none;
  }

  .grid {
    stroke: var(--line);
  }

  .line {
    stroke: var(--green);
    stroke-width: 2;
    stroke-linejoin: round;
    stroke-linecap: round;
  }

  path.critical {
    stroke: var(--critical);
    stroke-width: 1.5;
    stroke-dasharray: 5 4;
  }

  text.critical {
    fill: var(--critical);
  }

  .cross {
    stroke: var(--off);
  }

  .now {
    fill: var(--green);
  }

  .watering {
    fill: var(--blue);
    stroke: var(--bg);
    stroke-width: 2;
  }
</style>
