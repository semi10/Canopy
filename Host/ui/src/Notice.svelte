<script lang="ts">
  import type { Snippet } from 'svelte'

  interface Props {
    title: string
    /** Needs the user now. */
    urgent?: boolean
    button?: string
    disabled?: boolean
    onclick?: () => void
    children: Snippet
  }
  const { title, urgent = false, button, disabled = false, onclick, children }: Props = $props()
</script>

<section class={{ urgent }} role={urgent ? 'alert' : 'status'}>
  <h2>{title}</h2>
  <p>{@render children()}</p>
  {#if button}
    <div><button {disabled} {onclick}>{button}</button></div>
  {/if}
</section>

<style>
  section {
    display: grid;
    gap: 6px;
    padding: 12px 14px;
    background: var(--card);
    border: 1px solid var(--line);
    border-left: 4px solid var(--warning);
    border-radius: 8px;
  }

  section.urgent {
    border-left-color: var(--critical);
  }

  h2 {
    margin: 0;
    font-size: 14px;
    font-weight: 600;
  }

  .urgent h2 {
    color: var(--critical);
  }

  div {
    margin-top: 4px;
  }
</style>
