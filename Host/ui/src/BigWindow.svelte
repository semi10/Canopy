<script lang="ts">
  // The larger window. The log is this computer's own copy, so it also shows without the C6.
  import { listen } from '@tauri-apps/api/event'
  import type { Snippet } from 'svelte'
  import Calibration from './Calibration.svelte'
  import Log from './Log.svelte'
  import Offline from './Offline.svelte'
  import Settings from './Settings.svelte'
  import Switch from './Switch.svelte'
  import type { LinkView, LiveView } from './lib/link.svelte'
  import { Startup } from './lib/startup.svelte'

  const {
    view,
    live,
    instead,
  }: {
    view: LinkView
    /** null: the settings are not known, and `instead` says why. */
    live: LiveView | null
    instead: Snippet
  } = $props()
  const connected = $derived(view.phase === 'connected')

  const startup = new Startup()

  const TABS = { log: 'Log', settings: 'Settings', calibration: 'Calibration' }
  type Tab = keyof typeof TABS
  // Where the popup or the tray menu opened it, and opens it again.
  let tab = $state<Tab>(location.hash === '#settings' ? 'settings' : 'log')
  void listen<Tab>('tab', (e) => (tab = e.payload))
</script>

<svelte:window onfocus={() => startup.load()} />

<nav>
  {#each Object.entries(TABS) as [id, name] (id)}
    <button aria-current={tab === id ? 'page' : undefined} onclick={() => (tab = id as Tab)}>
      {name}
    </button>
  {/each}
</nav>

<!-- All stay, so that switching tabs loses nothing typed or measured. -->
<div hidden={tab !== 'log'}>
  <Log newest={view.logNewest} {live} visible={tab === 'log'} />
</div>
{#if live}
  <div hidden={tab === 'log'}><Offline {view} {live} /></div>
  <div hidden={tab !== 'settings'}><Settings {live} {connected} /></div>
  <div hidden={tab !== 'calibration'}><Calibration {live} {connected} /></div>
{:else if tab !== 'log'}
  {@render instead()}
{/if}
<!-- This computer's own setting, so it also works without the C6. -->
<div class="computer" hidden={tab !== 'settings'}>
  <Switch
    label="Start Canopy with Windows"
    on={startup.on ?? false}
    disabled={startup.on === null || startup.busy}
    onclick={() => startup.set(!startup.on)}
  />
  {#if startup.error}<p class="error" role="alert">{startup.error}</p>{/if}
</div>

<style>
  nav {
    margin: -20px -20px 0;
    padding: 4px 12px 0;
    border-bottom: 1px solid var(--line);
  }

  nav button {
    padding: 10px 12px 7px;
    color: var(--muted);
    font-weight: 400;
    background: none;
    border: 0;
    border-bottom: 3px solid transparent;
    border-radius: 0;
  }

  nav button[aria-current] {
    color: var(--ink);
    font-weight: 600;
    border-bottom-color: var(--green);
  }

  .computer {
    padding-top: 14px;
    border-top: 1px solid var(--line);
  }

  div:not([hidden]) {
    display: flex;
    flex-direction: column;
    gap: 14px;
  }
</style>
