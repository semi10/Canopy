<script lang="ts">
  // The larger window. Its Log tab comes in task 7.6.
  import Calibration from './Calibration.svelte'
  import Offline from './Offline.svelte'
  import Settings from './Settings.svelte'
  import type { LinkView, LiveView } from './lib/link.svelte'

  const { view, live }: { view: LinkView; live: LiveView } = $props()
  const connected = $derived(view.phase === 'connected')

  const TABS = { settings: 'Settings', calibration: 'Calibration' }
  type Tab = keyof typeof TABS
  let tab = $state<Tab>('settings')
</script>

<nav>
  {#each Object.entries(TABS) as [id, name] (id)}
    <button aria-current={tab === id ? 'page' : undefined} onclick={() => (tab = id as Tab)}>
      {name}
    </button>
  {/each}
</nav>

<Offline {view} {live} />

<!-- Both stay, so that switching tabs loses nothing typed or measured. -->
<div hidden={tab !== 'settings'}><Settings {live} {connected} /></div>
<div hidden={tab !== 'calibration'}><Calibration {live} {connected} /></div>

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

  div:not([hidden]) {
    display: flex;
    flex-direction: column;
    gap: 14px;
  }
</style>
