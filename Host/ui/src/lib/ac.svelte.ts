// The AC panel's state (src-tauri/src/ac.rs).
import { invoke } from '@tauri-apps/api/core'

export type Mode = 'auto' | 'cool' | 'heat' | 'dry' | 'fan'
export type Fan = 'auto' | 'low' | 'medium' | 'high'

export interface AcState {
  /** What it was last sent; null: not switched from here yet. */
  on: boolean | null
  mode: Mode
  tempC: number
  fan: Fan
}

export const TEMP_MIN = 16
export const TEMP_MAX = 30

/** Several quick presses make one signal. */
const SETTLE_MS = 700

export class Ac {
  /** What the panel shows: the last state sent, with the changes about to be sent. */
  shown = $state<AcState | null>(null)
  error = $state<string | null>(null)
  /** On or Off is on its way. */
  switching = $state(false)
  private timer: number | undefined
  /** One signal after the other. */
  private last: Promise<void> = Promise.resolve()

  constructor() {
    void this.load()
  }

  private async load() {
    try {
      this.shown = await invoke<AcState>('ac')
    } catch (e) {
      this.error = String(e)
    }
  }

  change(part: Partial<Omit<AcState, 'on'>>) {
    if (!this.shown) return
    this.shown = { ...this.shown, ...part }
    clearTimeout(this.timer)
    this.timer = window.setTimeout(() => {
      this.timer = undefined
      void this.send('keep')
    }, SETTLE_MS)
  }

  async power(power: 'off' | 'switch') {
    clearTimeout(this.timer)
    this.timer = undefined
    this.switching = true
    await this.send(power)
    this.switching = false
  }

  private send(power: 'off' | 'keep' | 'switch') {
    this.last = this.last.then(async () => {
      this.error = null
      try {
        const sent = await invoke<AcState>('ac_send', { want: $state.snapshot(this.shown), power })
        // Keep what was changed meanwhile: it is sent next.
        if (this.shown) this.shown = { ...this.shown, on: sent.on }
      } catch (e) {
        this.error = String(e)
        if (this.timer === undefined) await this.load()
      }
    })
    return this.last
  }
}
