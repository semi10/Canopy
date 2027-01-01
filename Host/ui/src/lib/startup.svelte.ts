// Starting with Windows (src-tauri/src/startup.rs).
import { invoke } from '@tauri-apps/api/core'

export class Startup {
  /** null until known. */
  on = $state<boolean | null>(null)
  /** The user was not asked yet. */
  ask = $state(false)
  busy = $state(false)
  error = $state<string | null>(null)

  constructor() {
    void this.load()
  }

  /** Again when a window gets the focus: the other one or the Task Manager may have changed it. */
  async load() {
    try {
      const { on, ask } = await invoke<{ on: boolean; ask: boolean }>('autostart')
      this.on = on
      this.ask = ask
    } catch (e) {
      this.error = String(e)
    }
  }

  async set(on: boolean) {
    this.busy = true
    this.error = null
    try {
      await invoke('set_autostart', { on })
      await this.load()
    } catch (e) {
      this.error = String(e)
    } finally {
      this.busy = false
    }
  }
}
