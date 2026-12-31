// What the Rust side knows about the C6. The types match src-tauri/src/view.rs.
import { invoke } from '@tauri-apps/api/core'
import { listen } from '@tauri-apps/api/event'

export interface LiveView {
  percent: number | null
  millivolts: number | null
  /** When it arrived, in ms since 1970. The times below count from here. */
  at: number
  flags: Flag[]
  /** Why automatic watering is not ready; empty = ready. */
  blockers: Blocker[]
  pump: 'off' | 'automatic' | 'manual' | 'other'
  pumpElapsedMs: number
  pumpPlannedMs: number
  nextHourlyS: number
  checkS: number | null
  automatic: boolean
  critical: number
  amountMl: number | null
  /** In 0.1 ml/s. */
  flowDml: number
  soakMin: number
  perDay: number
  dryMv: number | null
  wetMv: number | null
  /** The last calibration the C6 finished; the number changes with each. */
  calibration: {
    number: number
    refusal: string | null
    millivolts: number | null
    spreadMv: number
  }
}

export type Flag =
  | 'notCalibrated'
  | 'outOfRange'
  | 'noReading'
  | 'fault'
  | 'limitWarning'
  | 'settingsReset'
  | 'logUnavailable'
  | 'calibrating'

export type Blocker =
  | 'off'
  | 'noAmount'
  | 'notCalibrated'
  | 'outOfRange'
  | 'fault'
  | 'dailyLimit'
  | 'busy'

export type Action =
  | { do: 'acknowledge' | 'water' | 'stop' | 'flowRun' | 'clearSettingsReset' | 'reformatLog' }
  | { do: 'automatic'; on: boolean }
  | { do: 'calibrate'; wet: boolean }
  | ({ do: 'settings' } & SettingsChange)

/** Only the ones given change. */
export interface SettingsChange {
  critical?: number
  amountMl?: number
  flowDml?: number
  soakMin?: number
  perDay?: number
}

export interface LinkView {
  phase: 'searching' | 'notPaired' | 'connecting' | 'connected'
  /** The C6 is there but no longer accepts this computer. */
  refused: boolean
  problem: string | null
  logNewest: number
  live: LiveView | null
}

class LinkState {
  /** null until the Rust side has answered. */
  view = $state<LinkView | null>(null)
  /** Set if the app could not start its connection at all. */
  broken = $state<string | null>(null)
  pairing = $state(false)
  pairError = $state<string | null>(null)

  async start() {
    try {
      let heard = false
      await listen<LinkView>('link', (e) => {
        heard = true
        this.view = e.payload
      })
      const first = await invoke<LinkView>('link_state')
      // An event that came meanwhile is newer.
      if (!heard) this.view = first
    } catch (e) {
      this.broken = String(e)
    }
  }

  async pair(again: boolean) {
    this.pairing = true
    this.pairError = null
    try {
      await invoke('pair', { again })
    } catch (e) {
      this.pairError = String(e)
    } finally {
      this.pairing = false
    }
  }

  /** An action is on its way to the C6. */
  acting = $state(false)

  /** Returns why it did not work, or null. */
  async act(action: Action): Promise<string | null> {
    this.acting = true
    try {
      await invoke('act', { action })
      return null
    } catch (e) {
      return String(e)
    } finally {
      this.acting = false
    }
  }

  retry() {
    return invoke('retry')
  }
}

export const link = new LinkState()
