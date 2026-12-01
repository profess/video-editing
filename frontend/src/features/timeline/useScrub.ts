/**
 * Scrubbing the playhead (plan 05): press on the ruler (jump to the pointer, then follow it) or
 * on the playhead head (follow from where it is), drag, release. Pointer capture keeps the drag
 * alive outside the element; moves are coalesced to one playhead update per animation frame,
 * and release flushes the last position so it is exact.
 */
import { useEffect, useLayoutEffect, useRef, type PointerEvent as ReactPointerEvent } from 'react'

import { useEditorStore } from '@/features/editor/model'
import type { Ms } from '@/shared/lib/time'

import { pxToMs, scrubTime, type SnapContext } from './geometry'

export interface ScrubOptions {
  /** Timeline ms under a pointer x. */
  timeAt: (clientX: number) => Ms
  /** Snap context and project duration now, or null when there is no project yet. */
  context: () => { ctx: SnapContext; durationMs: Ms } | null
}

interface Scrub {
  mode: 'ruler' | 'head'
  startX: number
  startMs: Ms
}

export function useScrub(options: ScrubOptions) {
  const optionsRef = useRef(options)
  useLayoutEffect(() => {
    optionsRef.current = options
  })
  const scrub = useRef<Scrub | null>(null)
  const pending = useRef<Ms | null>(null)
  const frame = useRef<number | null>(null)

  const apply = () => {
    frame.current = null
    const raw = pending.current
    pending.current = null
    const context = optionsRef.current.context()
    if (raw === null || context === null) return
    useEditorStore.getState().setPlayhead(scrubTime(raw, context.durationMs, context.ctx))
  }

  const rawTime = (event: ReactPointerEvent<HTMLElement>, current: Scrub): Ms =>
    current.mode === 'ruler'
      ? optionsRef.current.timeAt(event.clientX)
      : current.startMs + pxToMs(event.clientX - current.startX, useEditorStore.getState().pxPerSecond)

  const start = (mode: Scrub['mode']) => (event: ReactPointerEvent<HTMLElement>) => {
    if (event.button !== 0) return
    event.stopPropagation()
    event.preventDefault() // no text selection or focus jumps while dragging
    event.currentTarget.setPointerCapture(event.pointerId)
    const { playheadMs, setPlaying } = useEditorStore.getState()
    setPlaying(false)
    scrub.current = { mode, startX: event.clientX, startMs: playheadMs }
    if (mode === 'ruler') {
      pending.current = rawTime(event, scrub.current)
      apply() // a plain click still seeks immediately, as before
    }
    if (mode === 'head') event.currentTarget.focus()
  }

  const onPointerMove = (event: ReactPointerEvent<HTMLElement>) => {
    const current = scrub.current
    if (!current) return
    pending.current = rawTime(event, current)
    frame.current ??= requestAnimationFrame(apply)
  }

  const finish = () => {
    if (!scrub.current) return
    scrub.current = null
    if (frame.current !== null) cancelAnimationFrame(frame.current)
    apply() // flush the last position
  }

  useEffect(
    () => () => {
      if (frame.current !== null) cancelAnimationFrame(frame.current)
    },
    [],
  )

  return {
    onRulerPointerDown: start('ruler'),
    onHeadPointerDown: start('head'),
    onPointerMove,
    onPointerUp: finish,
    onPointerCancel: finish,
  }
}

export type ScrubHandlers = ReturnType<typeof useScrub>
