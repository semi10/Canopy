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
}

export type Flag =
  | 'notCalibrated'
  | 'outOfRange'
  | 'noReading'
  | 'fault'
  | 'limitWarning'
  | 'settingsReset'
  | 'logUnavailable'

export type Blocker =
  | 'off'
  | 'noAmount'
  | 'notCalibrated'
  | 'outOfRange'
  | 'fault'
  | 'dailyLimit'
  | 'busy'

export type Action =
  | { do: 'acknowledge' | 'water' | 'stop' | 'clearSettingsReset' }
  | { do: 'automatic'; on: boolean }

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
  actError = $state<string | null>(null)

  async act(action: Action) {
    this.acting = true
    this.actError = null
    try {
      await invoke('act', { action })
    } catch (e) {
      this.actError = String(e)
    } finally {
      this.acting = false
    }
  }

  retry() {
    return invoke('retry')
  }
}

export const link = new LinkState()
