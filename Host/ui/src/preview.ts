// Shows a page state in an ordinary browser, without the C6 or the Rust side:
// /preview.html?state=<name>, with &window for the larger window. Not part of Canopy.exe.
import { mockIPC, mockWindows } from '@tauri-apps/api/mocks'
import type { LinkView, LiveView } from './lib/link.svelte'

const base: LinkView = { phase: 'searching', refused: false, problem: null, logNewest: 0, live: null }
const live: LiveView = {
  percent: 78,
  millivolts: 1688,
  at: Date.now(),
  flags: [],
  blockers: [],
  pump: 'off',
  pumpElapsedMs: 0,
  pumpPlannedMs: 0,
  nextHourlyS: 2700,
  checkS: null,
  automatic: true,
  critical: 55,
  amountMl: 30,
  flowDml: 100,
  soakMin: 15,
  perDay: 1,
  dryMv: null,
  wetMv: 1645,
  calibration: { number: 0, refusal: null, millivolts: null, spreadMv: 0 },
}
const home = (change: Partial<LiveView>): LinkView => ({
  ...base,
  phase: 'connected',
  logNewest: 47,
  live: { ...live, ...change },
})
const states: Record<string, LinkView> = {
  searching: base,
  bluetoothOff: { ...base, problem: 'Bluetooth is switched off on this computer' },
  notPaired: { ...base, phase: 'notPaired' },
  connecting: { ...base, phase: 'connecting' },
  refused: { ...base, refused: true, problem: 'Connecting took too long' },
  home: home({}),
  nearCritical: home({ percent: 58, automatic: false, blockers: ['off'] }),
  watering: home({ pump: 'manual', pumpElapsedMs: 1000, pumpPlannedMs: 30_000, blockers: ['busy'] }),
  soaking: home({ percent: 54, checkS: 800, blockers: ['busy'] }),
  fault: home({ percent: 41, flags: ['fault'], blockers: ['fault', 'dailyLimit'] }),
  dailyLimit: home({ percent: 52, flags: ['limitWarning'], blockers: ['dailyLimit'] }),
  newBox: home({
    percent: null,
    millivolts: 1650,
    flags: ['notCalibrated', 'settingsReset'],
    blockers: ['off', 'noAmount', 'notCalibrated'],
    automatic: false,
    amountMl: null,
  }),
  noSensor: home({
    percent: null,
    millivolts: 3,
    flags: ['notCalibrated', 'outOfRange', 'logUnavailable'],
    blockers: ['notCalibrated', 'outOfRange'],
  }),
  lost: {
    ...home({ at: Date.now() - 20 * 60_000 }),
    phase: 'searching',
    problem: 'The connection was lost',
  },
}

const query = new URLSearchParams(location.search)
const name = query.get('state') ?? ''
const state = states[name]
if (state) {
  mockWindows(query.has('window') ? 'window' : 'main')
  mockIPC(
    async (command) => {
      if (command === 'link_state') return state
      if (command === 'act') throw 'The C6 is busy: try again.'
      if (command === 'pair') {
        await new Promise((r) => setTimeout(r, 2000))
        throw 'The Canopy box did not accept the pairing.'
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
    const w = document.createElement('a')
    w.href = `?state=${s}&window`
    w.textContent = 'window'
    const line = document.createElement('p')
    line.append(a, ' ', w)
    document.body.append(line)
  }
}
