// What the Rust side knows about the C6. The types match src-tauri/src/view.rs.
import { invoke } from '@tauri-apps/api/core'
import { listen } from '@tauri-apps/api/event'

export interface LiveView {
  percent: number | null
  millivolts: number | null
  /** When it arrived, in ms since 1970. */
  at: number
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

  retry() {
    return invoke('retry')
  }
}

export const link = new LinkState()
