/**
 * Normal / Plan agent modes (plan 09 §2.1, P9-b, P9-h). Normal applies edits right away
 * (`mode: "apply"`); Plan proposes them for review (`mode: "propose"`). Shift+Tab in the request
 * box cycles through `MODES` in order, so a later mode slots in without changing the key.
 */
import type { AgentMode } from '@/shared/api/types'

export type UiMode = 'normal' | 'plan'

export const MODES: readonly UiMode[] = ['normal', 'plan']
export const MODE_STORAGE_KEY = 'agentMode'

export const MODE_LABEL: Record<UiMode, string> = { normal: 'Normal', plan: 'Plan' }
export const MODE_ANNOUNCEMENT: Record<UiMode, string> = {
  normal: 'Normal mode: changes are applied right away',
  plan: 'Plan mode: changes are proposed for review',
}

export function nextMode(mode: UiMode): UiMode {
  return MODES[(MODES.indexOf(mode) + 1) % MODES.length] ?? 'normal'
}

/** The remembered mode; anything but "plan" (or no storage) reads as Normal. */
export function readStoredMode(): UiMode {
  try {
    return localStorage.getItem(MODE_STORAGE_KEY) === 'plan' ? 'plan' : 'normal'
  } catch {
    return 'normal'
  }
}

export function storeMode(mode: UiMode): void {
  try {
    localStorage.setItem(MODE_STORAGE_KEY, mode)
  } catch {
    // Private mode or disabled storage: the mode just isn't remembered.
  }
}

export const requestMode = (mode: UiMode): AgentMode => (mode === 'plan' ? 'propose' : 'apply')
