// Shows a page state in an ordinary browser, without the C6 or the Rust side:
// /preview.html?state=<name>. Not part of Canopy.exe.
import { mockIPC, mockWindows } from '@tauri-apps/api/mocks'
import type { LinkView } from './lib/link.svelte'

const base: LinkView = { phase: 'searching', refused: false, problem: null, logNewest: 0, live: null }
const live = { percent: 72, millivolts: 1688, at: Date.now() - 20 * 60_000 }
const states: Record<string, LinkView> = {
  searching: base,
  bluetoothOff: { ...base, problem: 'Bluetooth is switched off on this computer' },
  notPaired: { ...base, phase: 'notPaired' },
  connecting: { ...base, phase: 'connecting' },
  refused: { ...base, refused: true, problem: 'Connecting took too long' },
  connected: { ...base, phase: 'connected', logNewest: 47, live },
  noPercent: { ...base, phase: 'connected', logNewest: 47, live: { ...live, percent: null } },
  lost: { ...base, problem: 'The connection was lost', logNewest: 47, live },
}

const name = new URLSearchParams(location.search).get('state') ?? ''
const state = states[name]
if (state) {
  mockWindows('main')
  mockIPC(
    async (command) => {
      if (command === 'link_state') return state
      if (command === 'pair') {
        await new Promise((r) => setTimeout(r, 2000))
        throw 'Canopy did not accept the pairing.'
      }
    },
    { shouldMockEvents: true },
  )
  await import('./main')
} else {
  for (const s of Object.keys(states)) {
    const a = document.createElement('a')
    a.href = `?state=${s}`
    a.textContent = s
    a.style.display = 'block'
    document.body.append(a)
  }
}
