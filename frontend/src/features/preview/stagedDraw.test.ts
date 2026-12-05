import { expect, it, vi } from 'vitest'

import { StagedDraw } from './stagedDraw'

it('publishes only the newer paused frame when a delayed draw finishes', async () => {
  const canvas = document.createElement('canvas')
  const drawImage = vi.fn()
  const mock = vi
    .spyOn(HTMLCanvasElement.prototype, 'getContext')
    .mockReturnValue({ drawImage } as unknown as CanvasRenderingContext2D)
  try {
    const controller = new StagedDraw(canvas, (error) => {
      throw error
    })
    let release!: () => void
    let releaseNew!: () => void
    const delayed = new Promise<void>((resolve) => {
      release = resolve
    })
    const newer = new Promise<void>((resolve) => {
      releaseNew = resolve
    })
    controller.submit({ frame: 1, width: 20, height: 10, paint: () => delayed }, true)
    controller.submit({ frame: 2, width: 20, height: 10, paint: () => newer }, true)
    release()
    await Promise.resolve()
    expect(canvas.dataset.frame).toBeUndefined()
    expect(drawImage).not.toHaveBeenCalled()
    releaseNew()
    await new Promise<void>((resolve) => controller.whenIdle(resolve))
    expect(canvas.dataset.frame).toBe('2')
    expect(drawImage).toHaveBeenCalledOnce()
  } finally {
    mock.mockRestore()
  }
})

it('discards the in-flight and pending frames on a mode or resize invalidation', async () => {
  const canvas = document.createElement('canvas')
  const drawImage = vi.fn()
  const mock = vi
    .spyOn(HTMLCanvasElement.prototype, 'getContext')
    .mockReturnValue({ drawImage } as unknown as CanvasRenderingContext2D)
  try {
    const controller = new StagedDraw(canvas, (error) => {
      throw error
    })
    let release!: () => void
    const inFlight = new Promise<void>((resolve) => {
      release = resolve
    })
    const pending = vi.fn(async () => undefined)
    controller.submit({ frame: 1, width: 20, height: 10, paint: () => inFlight }, false)
    controller.submit({ frame: 2, width: 20, height: 10, paint: pending }, false)
    controller.invalidate()
    controller.submit({ frame: 3, width: 40, height: 30, paint: async () => undefined }, false)
    release()
    await new Promise<void>((resolve) => controller.whenIdle(resolve))
    expect(pending).not.toHaveBeenCalled()
    expect(drawImage).toHaveBeenCalledOnce()
    expect(canvas.dataset.frame).toBe('3')
    expect([canvas.width, canvas.height]).toEqual([40, 30])
  } finally {
    mock.mockRestore()
  }
})
