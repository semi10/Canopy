<script lang="ts">
  // This computer's copy of the log: a chart and a list, newest first.
  import { invoke } from '@tauri-apps/api/core'
  import Chart from './Chart.svelte'
  import type { LiveView } from './lib/link.svelte'
  import { since, when, type Entry } from './lib/log'

  const {
    newest,
    live,
    visible,
  }: { newest: number; live: LiveView | null; visible: boolean } = $props()

  let entries = $state.raw<Entry[] | null>(null)
  let error = $state<string | null>(null)
  let now = $state(0)
  let loading = false
  let loaded = -1

  async function load() {
    // While a long log arrives, `newest` changes faster than this.
    if (loading) return
    loading = true
    while (loaded !== newest) {
      const wanted = newest
      try {
        entries = await invoke<Entry[]>('log_entries')
        error = null
      } catch (e) {
        error = String(e)
      }
      now = Date.now() / 1000
      loaded = wanted
    }
    loading = false
  }
  $effect(() => {
    if (visible && newest >= 0) void load()
  })

  const DAY = 86_400
  const RANGES = { Week: 7, Month: 30, Everything: null }
  type Range = keyof typeof RANGES
  let range = $state<Range>('Week')
  let every = $state(false)
  const PAGE = 100
  let most = $state(PAGE)

  // Before the C6 was heard, the newest usable reading tells.
  const calibrated = $derived(
    live
      ? live.dryMv !== null && live.wetMv !== null
      : (entries?.filter((e) => (e.millivolts ?? 0) >= 100).at(-1)?.percent ?? null) !== null,
  )

  const first = $derived(entries?.find((e) => e.at !== null)?.at ?? now)
  const from = $derived(RANGES[range] === null ? Math.min(first, now - DAY) : now - RANGES[range]! * DAY)
  const inRange = $derived(
    entries === null ? [] : RANGES[range] === null ? entries : since(entries, from),
  )
  const latest = $derived(inRange.filter((e) => e.kind === 'routine').at(-1))
  const listed = $derived(
    inRange.filter((e) => every || e.kind !== 'routine' || e === latest).reverse(),
  )

  const after = (s: number) =>
    s < 3600 ? `${Math.floor(s / 60)} min after` : `${Math.floor(s / 3600)} h ${Math.floor((s % 3600) / 60)} min after`
</script>

{#if error}
  <p class="error" role="alert">{error}</p>
{/if}
{#if entries?.length === 0}
  <p class="muted">Nothing is recorded yet.</p>
{:else if entries}
  <div class="bar" role="group" aria-label="Time shown">
    {#each Object.keys(RANGES) as name (name)}
      <button
        aria-pressed={range === name}
        onclick={() => {
          range = name as Range
          most = PAGE
        }}>{name}</button
      >
    {/each}
  </div>

  <Chart
    entries={inRange}
    {from}
    to={now}
    critical={live?.critical ?? null}
    {calibrated}
  />

  <label><input type="checkbox" bind:checked={every} /> List every hourly reading</label>

  <table>
    <tbody>
      {#each listed.slice(0, most) as e, i (e.seq)}
        {#if e.at === null && listed[i - 1]?.at !== null}
          <tr class="muted">
            <td colspan="3">
              Date unknown: the power went off before the clock was set. How long it was off is not
              known either.
            </td>
          </tr>
        {/if}
        <tr>
          <td class="muted">{e.at === null ? `${after(e.sinceStart ?? 0)} start` : when(e.at)}</td>
          <td class={{ problem: e.kind === 'problem', watering: e.kind === 'watering' }}>{e.title}</td>
          <td class="muted">{e.detail}</td>
        </tr>
      {/each}
    </tbody>
  </table>
  {#if listed.length === 0}
    <p class="muted">Nothing happened in this time.</p>
  {:else if listed.length > most}
    <div><button onclick={() => (most += PAGE)}>Show older ones</button></div>
  {/if}
{/if}

<style>
  .bar {
    display: flex;
    gap: 6px;
  }

  .bar button {
    padding: 5px 14px;
    font-weight: 400;
  }

  .bar button[aria-pressed='true'] {
    font-weight: 600;
    color: var(--on-green);
    background: var(--green);
    border-color: transparent;
  }

  label {
    display: flex;
    align-items: center;
    gap: 8px;
  }

  label input {
    width: auto;
    margin: 0;
  }

  table {
    width: 100%;
    border-collapse: collapse;
  }

  td {
    padding: 7px 12px 7px 0;
    vertical-align: top;
    border-top: 1px solid var(--line);
  }

  td:first-child {
    white-space: nowrap;
  }

  td[colspan] {
    white-space: normal;
  }

  .problem {
    color: var(--critical);
    font-weight: 600;
  }

  .watering {
    color: var(--blue);
    font-weight: 600;
  }
</style>
