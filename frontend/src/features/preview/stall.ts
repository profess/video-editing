/** `HTMLMediaElement.HAVE_FUTURE_DATA`: the element can play forward from its position. */
export const HAVE_FUTURE_DATA = 3
/** An active element may stay below `HAVE_FUTURE_DATA` this long before the clock holds (D8). */
export const STALL_LIMIT_MS = 100

export interface StallDecision {
  hold: boolean
  stalledSinceMs: number | null
}

/**
 * Hold the clock once any required element has been below `HAVE_FUTURE_DATA` for more than
 * `STALL_LIMIT_MS`; release (`stalledSinceMs: null`) only when every element can play.
 */
export function stallDecision(
  readyStates: readonly number[],
  stalledSinceMs: number | null,
  nowMs: number,
): StallDecision {
  if (readyStates.every((state) => state >= HAVE_FUTURE_DATA)) return { hold: false, stalledSinceMs: null }
  const since = stalledSinceMs ?? nowMs
  return { hold: nowMs - since > STALL_LIMIT_MS, stalledSinceMs: since }
}
