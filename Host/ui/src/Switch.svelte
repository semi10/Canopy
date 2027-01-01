<script lang="ts">
  interface Props {
    label: string
    on: boolean
    disabled?: boolean
    onclick: () => void
  }
  const { label, on, disabled = false, onclick }: Props = $props()
  const id = $props.id()
</script>

<div class="switch-row">
  <span {id}>{label}</span>
  <button class="switch" role="switch" aria-checked={on} aria-labelledby={id} {disabled} {onclick}>
    <span></span>
  </button>
</div>

<style>
  .switch-row {
    display: flex;
    align-items: center;
    justify-content: space-between;
  }

  .switch {
    width: 44px;
    height: 24px;
    padding: 3px;
    display: flex;
    background: var(--off);
    border: 0;
    border-radius: 12px;
  }

  .switch span {
    width: 18px;
    height: 18px;
    background: #ffffff;
    border-radius: 9px;
    transition: transform 0.12s;
  }

  .switch[aria-checked='true'] {
    background: var(--green);
  }

  .switch[aria-checked='true'] span {
    transform: translateX(20px);
  }
</style>
