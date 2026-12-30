<script lang="ts">
  const { percent, critical }: { percent: number | null; critical: number } = $props()

  // Half a circle, from 0 % on the left to 100 % on the right.
  const R = 54
  const at = (p: number, r = R) => {
    const a = Math.PI * (1 - p / 100)
    return `${(66 + r * Math.cos(a)).toFixed(1)} ${(64 - r * Math.sin(a)).toFixed(1)}`
  }
  const arc = (p: number) => `M${at(0)}A${R} ${R} 0 0 1 ${at(p)}`

  // As the tray icon: green fading to yellow towards critical, then red.
  const colour = $derived.by(() => {
    if (percent === null) return 'transparent'
    if (percent <= critical) return 'var(--critical)'
    return `hsl(${48 + (82 * (percent - critical)) / (100 - critical)} 58% 40%)`
  })
</script>

<svg
  viewBox="0 0 132 74"
  width="132"
  height="74"
  role="img"
  aria-label={percent === null ? 'No moisture value' : `Soil moisture ${percent} %`}
>
  <path class="track" d={arc(100)} />
  {#if percent !== null && percent > 0}
    <path d={arc(percent)} stroke={colour} />
  {/if}
  <path class="critical" d="M{at(critical, R - 9)}L{at(critical, R + 9)}" />
  <text x="66" y="66" text-anchor="middle">{percent === null ? '–' : `${percent} %`}</text>
</svg>

<style>
  path {
    fill: none;
    stroke-width: 10;
    stroke-linecap: round;
  }

  .track {
    stroke: var(--line);
  }

  .critical {
    stroke: var(--critical);
    stroke-width: 3;
    stroke-linecap: butt;
  }

  text {
    fill: var(--ink);
    font-size: 27px;
    font-weight: 600;
  }
</style>
