import { useEffect, useLayoutEffect, useRef } from 'react'

/**
 * Global keyboard shortcuts. Keys use `mod` for ⌘ (macOS) / Ctrl (others), e.g.
 * `{ "mod+z": undo, "shift+mod+z": redo, " ": togglePlay, "s": split }`.
 * Shortcuts are ignored while typing in inputs, textareas, selects, or contenteditable, inside
 * dialogs, and on focused sliders (they handle their own arrow keys).
 */
export type HotkeyMap = Record<string, (event: KeyboardEvent) => void>

const isMac = typeof navigator !== 'undefined' && /Mac|iPhone|iPad/.test(navigator.platform)

export function hotkeyOf(event: KeyboardEvent): string {
  const parts: string[] = []
  if (event.shiftKey) parts.push('shift')
  if (event.altKey) parts.push('alt')
  if (isMac ? event.metaKey : event.ctrlKey) parts.push('mod')
  parts.push(event.key.length === 1 ? event.key.toLowerCase() : event.key)
  return parts.join('+')
}

export function isTyping(target: EventTarget | null): boolean {
  if (!(target instanceof HTMLElement)) return false
  return (
    target.isContentEditable ||
    ['INPUT', 'TEXTAREA', 'SELECT'].includes(target.tagName) ||
    target.closest('[role="dialog"]') !== null ||
    target.closest('[role="slider"]') !== null
  )
}

export function useHotkeys(map: HotkeyMap, enabled = true): void {
  const mapRef = useRef(map)
  useLayoutEffect(() => {
    mapRef.current = map
  })

  useEffect(() => {
    if (!enabled) return
    const onKeyDown = (event: KeyboardEvent) => {
      if (isTyping(event.target)) return
      const handler = mapRef.current[hotkeyOf(event)]
      if (handler) {
        event.preventDefault()
        handler(event)
      }
    }
    window.addEventListener('keydown', onKeyDown)
    return () => window.removeEventListener('keydown', onKeyDown)
  }, [enabled])
}
