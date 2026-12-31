<script lang="ts">
  import { link } from './lib/link.svelte'
  import { getCurrentWindow } from '@tauri-apps/api/window'
  import BigWindow from './BigWindow.svelte'
  import Home from './Home.svelte'
  import Looking from './Looking.svelte'
  import Pairing from './Pairing.svelte'

  void link.start()

  const popup = getCurrentWindow().label === 'main'
  const view = $derived(link.view)
</script>

<main>
  {#if link.broken}
    <h1>Canopy could not start</h1>
    <p class="error" role="alert">{link.broken}</p>
  {:else if view}
    {#if link.pairing || view.phase === 'notPaired' || view.refused}
      <Pairing again={view.refused} />
    {:else if view.live && !popup}
      <BigWindow {view} live={view.live} />
    {:else if view.live}
      <Home {view} live={view.live} />
    {:else}
      <Looking {view} />
    {/if}
  {/if}
</main>

<style>
  main {
    box-sizing: border-box;
    min-height: 100vh;
    padding: 20px;
    display: flex;
    flex-direction: column;
    gap: 14px;
  }
</style>
