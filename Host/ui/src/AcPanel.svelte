<script lang="ts">
  // Shows what the AC was last sent: it gives no answer (System ADR-008).
  import { Ac, TEMP_MAX, TEMP_MIN, type Fan, type Mode } from './lib/ac.svelte'

  const { connected }: { connected: boolean } = $props()

  const MODES: [Mode, string][] = [
    ['auto', 'Auto'],
    ['cool', 'Cool'],
    ['heat', 'Heat'],
    ['dry', 'Dry'],
    ['fan', 'Fan'],
  ]
  const FANS: [Fan, string][] = [
    ['auto', 'Auto'],
    ['low', 'Low'],
    ['medium', 'Medium'],
    ['high', 'High'],
  ]

  const ac = new Ac()
  const shown = $derived(ac.shown)
  const disabled = $derived(!connected || ac.switching)
</script>

{#snippet choices(label: string, all: [string, string][], now: string, pick: (v: string) => void)}
  <div class="choices" role="group" aria-label={label}>
    {#each all as [value, name] (value)}
      <button aria-pressed={value === now} {disabled} onclick={() => pick(value)}>{name}</button>
    {/each}
  </div>
{/snippet}

{#if shown}
  <section aria-label="Air conditioner" class={{ old: !connected }}>
    <div class="temperature">
      <button
        aria-label="Cooler"
        disabled={disabled || shown.tempC <= TEMP_MIN}
        onclick={() => ac.change({ tempC: shown.tempC - 1 })}>−</button
      >
      <output>{shown.tempC} °C</output>
      <button
        aria-label="Warmer"
        disabled={disabled || shown.tempC >= TEMP_MAX}
        onclick={() => ac.change({ tempC: shown.tempC + 1 })}>+</button
      >
    </div>
    {@render choices('Mode', MODES, shown.mode, (v) => ac.change({ mode: v as Mode }))}
    {@render choices('Fan speed', FANS, shown.fan, (v) => ac.change({ fan: v as Fan }))}
    <div class="power">
      <!-- The AC only knows "switch over": On while it is on would switch it off. -->
      <button
        class="big"
        aria-pressed={shown.on === true}
        disabled={disabled || shown.on === true}
        onclick={() => ac.power('switch')}>On</button
      >
      <button class="big" aria-pressed={shown.on === false} {disabled} onclick={() => ac.power('off')}
        >Off</button
      >
    </div>
    {#if ac.error}<p class="error" role="alert">{ac.error}</p>{/if}
  </section>
{/if}

<style>
  section {
    display: grid;
    gap: 12px;
    padding-top: 14px;
    border-top: 1px solid var(--line);
  }

  .old {
    filter: grayscale(1);
  }

  .temperature {
    display: flex;
    align-items: center;
    justify-content: center;
    gap: 22px;
  }

  .temperature button {
    width: 44px;
    height: 44px;
    padding: 0;
    font-size: 24px;
    line-height: 1;
    color: var(--blue);
    background: var(--blue-soft);
    border: 0;
    border-radius: 22px;
  }

  output {
    min-width: 100px;
    font-size: 36px;
    font-weight: 600;
    line-height: 1;
    text-align: center;
  }

  .choices {
    display: grid;
    grid-auto-flow: column;
    grid-auto-columns: 1fr;
    gap: 2px;
    padding: 3px;
    background: var(--blue-soft);
    border-radius: 8px;
  }

  .choices button {
    height: 34px;
    padding: 0;
    font-size: 13px;
    font-weight: 400;
    background: transparent;
    border: 0;
  }

  .power {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 10px;
  }

  button[aria-pressed='true'] {
    font-weight: 600;
    color: var(--on-blue);
    background: var(--blue);
    border-color: transparent;
  }

  /* It shows the state, so it must not look switched off. */
  section:not(.old) .power button[aria-pressed='true'] {
    opacity: 1;
  }
</style>
