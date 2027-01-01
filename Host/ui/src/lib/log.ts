// The log as the Rust side gives it. The types match src-tauri/src/log_view.rs.

export interface Entry {
  seq: number
  /** Unix seconds; null: the date is unknown, and only `sinceStart` is there. */
  at: number | null
  sinceStart: number | null
  /** `routine`: an hourly reading after which nothing happened. */
  kind: 'routine' | 'reading' | 'watering' | 'problem' | 'other'
  title: string
  detail: string
  /** Of a reading. */
  percent: number | null
  millivolts: number | null
}

/** The entries from `from` (Unix seconds) on, with those of unknown date beside them. */
export function since(entries: Entry[], from: number): Entry[] {
  let start = entries.findIndex((e) => e.at !== null && e.at >= from)
  if (start < 0) start = entries.length
  while (start > 0 && entries[start - 1]!.at === null) start--
  return entries.slice(start)
}

const time: Intl.DateTimeFormatOptions = { hour: '2-digit', minute: '2-digit' }

/** "Today 13:32", "Sunday 15:10", "12 Dec 09:04". */
export function when(at: number): string {
  const date = new Date(at * 1000)
  const midnight = new Date()
  midnight.setHours(0, 0, 0, 0)
  const days = Math.ceil((midnight.getTime() - date.getTime()) / 86_400_000)
  const clock = date.toLocaleTimeString([], time)
  if (days === 0) return `Today ${clock}`
  if (days === 1) return `Yesterday ${clock}`
  if (days > 1 && days < 7) return `${date.toLocaleDateString([], { weekday: 'long' })} ${clock}`
  const year = date.getFullYear() === midnight.getFullYear() ? undefined : 'numeric'
  return `${date.toLocaleDateString([], { day: 'numeric', month: 'short', year })} ${clock}`
}
