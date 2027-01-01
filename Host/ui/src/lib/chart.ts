// The numbers behind the moisture chart. Times are in Unix seconds.
import type { Entry } from './log'

export interface Point {
  at: number
  value: number
}

const HOUR = 3600
const DAY = 24 * HOUR

/** What the chart draws: the % if the sensor is calibrated now and there is any, otherwise
 * the sensor's own mV. Single old readings with a % must not hide all those without. */
export function points(
  entries: Entry[],
  calibrated: boolean,
): { unit: '%' | 'mV'; points: Point[] } {
  const unit = calibrated && entries.some((e) => e.at !== null && e.percent !== null) ? '%' : 'mV'
  const points: Point[] = []
  for (const e of entries) {
    // Outside this range the sensor is not connected (System ADR-010).
    const mv = e.millivolts !== null && e.millivolts >= 100 && e.millivolts <= 3100 ? e.millivolts : null
    const value = unit === '%' ? e.percent : mv
    if (e.at !== null && value !== null) points.push({ at: e.at, value })
  }
  // A corrected clock can put a later record at an earlier time.
  points.sort((a, b) => a.at - b.at)
  return { unit, points }
}

/** Averages the points so that there is at most one per `width` seconds. */
export function thin(points: Point[], width: number): Point[] {
  if (width <= HOUR) return points
  const out: Point[] = []
  let sum = { slot: NaN, at: 0, value: 0, n: 0 }
  const flush = () => sum.n > 0 && out.push({ at: sum.at / sum.n, value: sum.value / sum.n })
  for (const p of points) {
    const slot = Math.floor(p.at / width)
    if (slot !== sum.slot) {
      flush()
      sum = { slot, at: 0, value: 0, n: 0 }
    }
    sum.at += p.at
    sum.value += p.value
    sum.n++
  }
  flush()
  return out
}

/** Splits the line where readings are missing, so that it doesn't invent any. */
export function runs(points: Point[], width: number): Point[][] {
  const out: Point[][] = []
  let last = -Infinity
  for (const p of points) {
    if (p.at - last > Math.max(2.5 * HOUR, 2.5 * width)) out.push([])
    out.at(-1)!.push(p)
    last = p.at
  }
  return out
}

/** The axis: its ends and its grid lines. */
export function scale(values: number[], unit: '%' | 'mV'): { low: number; high: number; ticks: number[] } {
  const min = Math.min(...values)
  const max = Math.max(...values)
  const step =
    unit === '%' ? 20 : ([10, 20, 50, 100, 200, 500].find((s) => (max - min) / s <= 4) ?? 1000)
  const low = Math.floor(min / step) * step
  const high = unit === '%' ? 100 : Math.max(Math.ceil(max / step) * step, low + step)
  const ticks: number[] = []
  for (let t = low; t <= high; t += step) ticks.push(t)
  return { low, high, ticks }
}

/** Dates below the chart, at most `most` of them: each at the start of its day or month. */
export function dates(from: number, to: number, most: number): { at: number; label: string }[] {
  const days = (to - from) / DAY
  const dayStep = [1, 2, 7, 14].find((s) => days / s <= most)
  const monthStep = [1, 2, 3, 6].find((s) => days / 30 / s <= most) ?? 12
  const d = new Date(from * 1000)
  d.setHours(0, 0, 0, 0)
  if (!dayStep) d.setMonth(0, 1)
  const label = (d: Date) =>
    !dayStep
      ? d.toLocaleDateString([], d.getMonth() === 0 ? { year: 'numeric' } : { month: 'short' })
      : days <= 8
        ? d.toLocaleDateString([], { weekday: 'short' })
        : d.toLocaleDateString([], { day: 'numeric', month: 'short' })
  const out: { at: number; label: string }[] = []
  while (d.getTime() / 1000 <= to) {
    if (d.getTime() / 1000 >= from) out.push({ at: d.getTime() / 1000, label: label(d) })
    if (dayStep) d.setDate(d.getDate() + dayStep)
    else d.setMonth(d.getMonth() + monthStep)
  }
  return out
}
