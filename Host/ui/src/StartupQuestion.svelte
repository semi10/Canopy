<script lang="ts">
  // Asked once, on the first run. It does not need the C6.
  import { Startup } from './lib/startup.svelte'

  const startup = new Startup()
</script>

<svelte:window onfocus={() => startup.load()} />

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
</style>
