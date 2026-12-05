/** Re-seek a playing element whose presented frame is more than this far from the clock (D10). */
export const DRIFT_LIMIT_MS = 100

export type DriftAction = 'ok' | 'reseek' | 'hold'

/** Decide what to do with a playing element given the clock's expected source time. */
export function driftAction(expectedSourceMs: number, elementMs: number, seeking: boolean): DriftAction {
  if (seeking) return 'hold'
  return Math.abs(expectedSourceMs - elementMs) > DRIFT_LIMIT_MS ? 'reseek' : 'ok'
}
