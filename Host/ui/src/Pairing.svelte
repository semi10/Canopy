<script lang="ts">
  import { link } from './lib/link.svelte'

  /** `again`: the box has forgotten this computer. */
  const { again }: { again: boolean } = $props()
</script>

<h1>{again ? 'Pair with Canopy again' : 'Pair with Canopy'}</h1>
<p class="muted">
  {again
    ? 'The Canopy box no longer accepts this computer. Pairing again usually fixes it.'
    : 'A Canopy box is nearby. Pair this computer with it once; after that it connects by itself.'}
</p>
<ol>
  <li>Press the button on the box <strong>three times, quickly</strong>.</li>
  <li>Its blue light starts blinking, for up to a minute.</li>
  <li>While it blinks, click <strong>Pair</strong>.</li>
</ol>
{#if link.pairError && !link.pairing}
  <p class="error" role="alert">{link.pairError}</p>
{/if}
<div class="action">
  <button class="main" disabled={link.pairing} onclick={() => link.pair(again)}>
    {link.pairing ? 'Pairing…' : 'Pair'}
  </button>
  {#if link.pairing}
    <span class="muted" role="status">This can take up to half a minute.</span>
  {/if}
</div>

<style>
  ol {
    margin: 0;
    padding: 14px 16px 14px 36px;
    display: grid;
    gap: 10px;
    background: var(--card);
    border: 1px solid var(--line);
    border-radius: 8px;
  }

  .action {
    display: flex;
    align-items: center;
    gap: 12px;
  }
</style>
