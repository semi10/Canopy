<script lang="ts">
  import { link } from './lib/link.svelte'
  import { invoke } from '@tauri-apps/api/core'
  import { getCurrentWindow } from '@tauri-apps/api/window'
  import BigWindow from './BigWindow.svelte'
  import Home from './Home.svelte'
  import Looking from './Looking.svelte'
  import Pairing from './Pairing.svelte'
  import StartupQuestion from './StartupQuestion.svelte'

  void link.start()

  const popup = getCurrentWindow().label === 'main'
  const view = $derived(link.view)
  const pairing = $derived(link.pairing || view?.phase === 'notPaired' || view?.refused)

  // The popup is as high as its contents. One more, as the height is rounded.
  let height = $state(0)
  $effect(() => {
    if (popup && height > 0) void invoke('fit_popup', { height: height + 1 })
  })

  // Until then it stays open after a start of Canopy, whatever takes the focus.
  function used() {
    if (popup) void invoke('popup_used')
  }

  function onkeydown(event: KeyboardEvent) {
    used()
    if (popup && event.key === 'Escape') void invoke('close_popup')
  }
</script>

<svelte:window {onkeydown} onpointerdown={used} />

<main class={{ popup }} bind:offsetHeight={height}>
  {#if link.broken}
    <h1>Canopy could not start</h1>
    <p class="error" role="alert">{link.broken}</p>
  {:else if view}
    {#snippet instead()}
      {#if pairing}
        <Pairing again={view.refused} />
      {:else}
        <Looking {view} />
      {/if}
    {/snippet}
    <!-- One thing at a time: after the pairing. -->
    {#if popup && !pairing}<StartupQuestion />{/if}
    {#if !popup}
      <BigWindow {view} live={pairing ? null : view.live} {instead} />
    {:else if view.live && !pairing}
      <Home {view} live={view.live} />
    {:else}
      {@render instead()}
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

  main.popup {
    min-height: 0;
  }
</style>
