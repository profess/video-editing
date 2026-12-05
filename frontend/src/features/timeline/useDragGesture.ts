/**
 * Pointer-driven drag for timeline items. While dragging, the item renders from the store's
 * dragPreview; on release the computed operation group is committed once. A press without
 * movement is a click (selection only).
 */
import { useRef, type PointerEvent as ReactPointerEvent } from 'react'
import { toast } from 'sonner'

import { useEditorStore } from '@/features/editor/model'
import type { Operation, OperationsResponse } from '@/shared/api/types'

import { pxToMs, rowAt, type DropRow, type DragKind, type DragModifiers, type DragResult } from './geometry'

const CLICK_TOLERANCE_PX = 3

export interface DragHandlers {
  /** Compute the preview and operations for the current pointer delta. */
  compute: (kind: DragKind, deltaMs: number, modifiers: DragModifiers, destination?: DropRow) => DragResult
  commit: (operations: Operation[]) => Promise<OperationsResponse | null>
  onClick: () => void
}

export function useDragGesture({ compute, commit, onClick }: DragHandlers) {
  const state = useRef<{
    kind: DragKind
    element: HTMLElement
    startX: number
    startY: number
    moved: boolean
    viewOnly: boolean
    last?: DragResult
  } | null>(null)

  const onPointerDown = (kind: DragKind) => (event: ReactPointerEvent<HTMLElement>) => {
    if (event.button !== 0) return
    event.stopPropagation()
    event.currentTarget.setPointerCapture(event.pointerId)
    // While a proposal is shown the item can be selected (inspected) but not dragged (plan 09).
    const viewOnly = useEditorStore.getState().reviewView === 'proposed'
    state.current = {
      kind,
      element: event.currentTarget,
      startX: event.clientX,
      startY: event.clientY,
      moved: false,
      viewOnly,
    }
  }

  const onPointerMove = (event: ReactPointerEvent<HTMLElement>) => {
    const drag = state.current
    if (!drag || drag.viewOnly) return
    const dx = event.clientX - drag.startX
    if (!drag.moved && Math.hypot(dx, event.clientY - drag.startY) < CLICK_TOLERANCE_PX) return
    drag.moved = true
    const pxPerSecond = useEditorStore.getState().pxPerSecond
    drag.last = compute(
      drag.kind,
      pxToMs(dx, pxPerSecond),
      { ripple: event.shiftKey },
      drag.kind === 'move' ? rowAt(event.clientX, event.clientY) : undefined,
    )
    drag.element.style.cursor = drag.last.rejection ? 'not-allowed' : ''
    useEditorStore.getState().setDragPreview(drag.last.preview)
  }

  // Pointer capture (taken on the pressed handle) is released by the browser on pointerup.
  const finish = async (cancelled: boolean) => {
    const drag = state.current
    state.current = null
    if (!drag) return
    drag.element.style.cursor = ''
    if (!drag.moved) {
      if (!cancelled) onClick()
      return
    }
    // Keep the preview until the server answers, so the item does not jump back and forth.
    if (!cancelled && drag.last?.rejection) toast.error(drag.last.rejection)
    else if (!cancelled && drag.last && drag.last.operations.length > 0) await commit(drag.last.operations)
    useEditorStore.getState().setDragPreview(null)
  }

  return {
    onPointerDown,
    onPointerMove,
    onPointerUp: () => void finish(false),
    onPointerCancel: () => void finish(true),
  }
}
