<script lang="ts">
  import Notice from './Notice.svelte'
  import { link, type LiveView, type SettingsChange } from './lib/link.svelte'

  const { live, connected }: { live: LiveView; connected: boolean } = $props()

  type Key = keyof SettingsChange
  interface Field {
    key: Key
    label: string
    unit: string
    hint: string
    min: number
    max: number
    /** What is shown is the C6's value divided by this. */
    scale?: number
  }

  // The ranges are the C6's own (System ADR-010), which checks them again.
  const FIELDS: Field[] = [
    {
      key: 'critical',
      label: 'Critical level',
      unit: '%',
      hint: 'Automatic watering starts when the soil is at or below this.',
      min: 5,
      max: 95,
    },
    {
      key: 'amountMl',
      label: 'Watering amount',
      unit: 'ml',
      hint: 'How much water one watering gives.',
      min: 1,
      max: 500,
    },
    {
      key: 'perDay',
      label: 'Waterings a day',
      unit: '',
      hint: 'The most automatic waterings in any 24 hours. Your own do not count.',
      min: 1,
      max: 4,
    },
    {
      key: 'soakMin',
      label: 'Soak time',
      unit: 'min',
      hint: 'How long after a watering Canopy checks that the soil is moist.',
      min: 1,
      max: 120,
    },
    {
      key: 'flowDml',
      label: 'Flow rate',
      unit: 'ml/s',
      hint: 'How fast the pump gives water. The Calibration tab can measure it.',
      min: 10,
      max: 500,
      scale: 10,
    },
  ]
  const MAX_RUN_S = 75

  /** What was typed and not saved yet. The other fields follow the C6. */
  let typed = $state<Partial<Record<Key, string>>>({})
  let error = $state<string | null>(null)
  let saved = $state(false)

  const shown = (f: Field) => typed[f.key] ?? String((live[f.key] ?? 0) / (f.scale ?? 1) || '')

  /** The value for the C6, or null if it is no number in the range. */
  function parse(f: Field): number | null {
    const text = shown(f).trim().replace(',', '.')
    const value = Number(text) * (f.scale ?? 1)
    const whole = Math.round(value)
    const ok = text !== '' && Math.abs(value - whole) < 1e-6 && whole >= f.min && whole <= f.max
    return ok ? whole : null
  }

  const change = $derived.by(() => {
    const c: SettingsChange = {}
    for (const f of FIELDS) {
      const value = parse(f)
      if (typed[f.key] !== undefined && value !== null && value !== live[f.key]) c[f.key] = value
    }
    return c
  })
  const wrong = $derived(FIELDS.filter((f) => typed[f.key] !== undefined && parse(f) === null))
  // One run takes 75 s at most (System ADR-007).
  const largest = $derived(Math.min(500, Math.floor(((change.flowDml ?? live.flowDml) * MAX_RUN_S) / 10)))
  const tooMuch = $derived((change.amountMl ?? live.amountMl ?? 0) > largest)
  const invalid = (f: Field) => wrong.includes(f) || (f.key === 'amountMl' && tooMuch)
  const ready = $derived(Object.keys(change).length > 0 && wrong.length === 0 && !tooMuch)

  async function save(e: SubmitEvent) {
    e.preventDefault()
    if (!ready) return
    saved = false
    error = await link.act({ do: 'settings', ...change })
    if (error === null) {
      typed = {}
      saved = true
    }
  }

  let reformat = $state(false)
</script>

{#if live.flags.includes('logUnavailable')}
  <Notice
    title="The log does not work"
    button={reformat ? 'Yes, start a new log' : 'Start a new log'}
    disabled={!connected || link.acting}
    onclick={async () => {
      if (reformat) error = await link.act({ do: 'reformatLog' })
      reformat = !reformat
    }}
  >
    {reformat
      ? 'This erases the log on the Canopy box. What this computer has already copied stays. Go on?'
      : 'Canopy cannot open its log, so nothing is recorded. A new log can be started.'}
  </Notice>
{/if}

<form onsubmit={save}>
  {#each FIELDS as f (f.key)}
    <label for={f.key}>{f.label}</label>
    <span class="field">
      <input
        id={f.key}
        inputmode="decimal"
        autocomplete="off"
        value={shown(f)}
        aria-invalid={invalid(f)}
        aria-describedby="{f.key}-hint"
        disabled={!connected}
        oninput={(e) => {
          typed[f.key] = e.currentTarget.value
          saved = false
        }}
      />
      {f.unit}
    </span>
    <p id="{f.key}-hint" class={invalid(f) ? 'error' : 'muted'}>
      {#if wrong.includes(f)}
        From {f.min / (f.scale ?? 1)} to {f.max / (f.scale ?? 1)} {f.unit}{f.scale
          ? ', with one decimal'
          : ', a whole number'}.
      {:else if f.key === 'amountMl' && (tooMuch || largest < 500)}
        At most {largest} ml at this flow rate.
      {:else}
        {f.hint}
      {/if}
    </p>
  {/each}
  <div class="action">
    <button class="main" disabled={!connected || link.acting || !ready}>Save</button>
    {#if Object.keys(typed).length > 0}
      <button type="button" onclick={() => (typed = {})}>Undo</button>
    {/if}
    {#if error}
      <span class="error" role="alert">{error}</span>
    {:else if saved}
      <span class="muted" role="status">Saved.</span>
    {/if}
  </div>
</form>

<style>
  form {
    display: grid;
    grid-template-columns: 130px 110px 1fr;
    align-items: center;
    gap: 14px 12px;
  }

  label {
    font-weight: 600;
  }

  .field {
    display: flex;
    align-items: center;
    gap: 6px;
  }

  input[aria-invalid='true'] {
    border-color: var(--critical);
  }

  .action {
    grid-column: 1 / -1;
    display: flex;
    align-items: center;
    gap: 12px;
  }
</style>
