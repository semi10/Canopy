// Shows a page state in an ordinary browser, without the C6 or the Rust side:
// /preview.html?state=<name>, with &window for the larger window,
// &ask for the question about starting with Windows. Not part of Canopy.exe.
import { mockIPC, mockWindows } from '@tauri-apps/api/mocks'
import type { LinkView, LiveView } from './lib/link.svelte'
import type { AcState } from './lib/ac.svelte'
import type { Entry } from './lib/log'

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
  dryMv: new URLSearchParams(location.search).has('mv') ? null : 1776,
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

/** 45 days: dries 1 % every 2 hours, is watered at 55 %. `mv`: as before the calibration. */
function log(mv: boolean): Entry[] {
  const now = Math.floor(Date.now() / 1000)
  const out: Entry[] = []
  const add = (at: number | null, kind: Entry['kind'], title: string, detail: string, percent: number | null = null) =>
    out.push({
      seq: out.length + 1,
      at,
      sinceStart: at === null ? out.length * 3600 : null,
      kind,
      title: mv && percent !== null ? `Reading ${Math.round(1776 - percent * 1.3)} mV` : title,
      detail,
      percent: mv ? null : percent,
      millivolts: percent === null ? null : Math.round(1776 - percent * 1.3),
    })
  add(now - 45 * 86_400 - 60, 'other', 'Canopy started', 'The power came on')
  let soil = 90
  for (let h = 45 * 24; h > 0; h--) {
    const at = now - h * 3600 + 1500
    if (h === 100) {
      add(null, 'other', 'Canopy started', 'The power came on')
      add(null, 'routine', 'Reading 70 %', 'No watering needed', 70)
    }
    if (h <= 100 && h > 84) continue
    if (h === 84) add(at - 60, 'other', 'Canopy started', 'The power came on')
    if (h === 30) add(at, 'other', 'Settings changed', 'Critical level 55 %')
    soil -= 0.5
    const p = Math.round(soil)
    if (soil > 55) {
      add(at, 'routine', `Reading ${p} %`, 'No watering needed', p)
      continue
    }
    add(at, 'reading', `Reading ${p} %`, 'Watering started', p)
    add(at + 3, 'watering', 'Automatic watering', '')
    const worked = h > 300 || h < 200
    if (worked) soil = 95
    add(at + 903, worked ? 'reading' : 'problem', `Check ${Math.round(soil)} %`, worked ? 'Watering worked' : 'Watering did not work', Math.round(soil))
    if (!worked) {
      add(at + 2000, 'other', 'Problem confirmed', 'With the button')
      soil = 95
    }
  }
  return out
}

const query = new URLSearchParams(location.search)
const name = query.get('state') ?? ''
const state = states[name]
let autostart = false
let answered = false
let ac: AcState = { on: null, mode: 'cool', tempC: 24, fan: 'auto' }
/** What the AC was sent, for the page checks. */
const sent: string[] = []
Object.assign(window, { sent })
if (state) {
  mockWindows(query.has('window') ? 'window' : 'main')
  mockIPC(
    async (command, args) => {
      if (command === 'link_state') return state
      if (command === 'log_entries') return query.has('empty') ? [] : log(query.has('mv'))
      if (command === 'last_watered') return Date.now() / 1000 - 3 * 86_400
      if (command === 'autostart') return { on: autostart, ask: query.has('ask') && !answered }
      if (command === 'set_autostart') {
        autostart = (args as { on: boolean }).on
        answered = true
        return
      }
      if (command === 'ac') return ac
      if (command === 'ac_send') {
        const { want, power } = args as { want: AcState; power: string }
        await new Promise((r) => setTimeout(r, 300))
        if (query.has('fail')) throw 'The infrared signal could not be sent.'
        sent.push(`${power} ${want.mode} ${want.tempC} ${want.fan}`)
        ac = { ...want, on: power === 'keep' ? ac.on : power === 'switch' }
        return ac
      }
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
