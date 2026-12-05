export interface DrawRequest {
  frame: number
  width: number
  height: number
  paint: (ctx: CanvasRenderingContext2D) => Promise<void>
}

/** Serialize staged draws and publish the frame and its diagnostic in the same turn. */
export class StagedDraw {
  private readonly canvas: HTMLCanvasElement
  private readonly staging = document.createElement('canvas')
  private generation = 0
  private pending: { request: DrawRequest; generation: number } | undefined
  private running = false
  private onIdle: (() => void) | undefined
  private readonly onError: (error: unknown) => void

  constructor(canvas: HTMLCanvasElement, onError: (error: unknown) => void) {
    this.canvas = canvas
    this.onError = onError
  }

  submit(request: DrawRequest, supersede: boolean): void {
    if (supersede) this.invalidate()
    this.pending = { request, generation: this.generation }
    if (!this.running) void this.drain()
  }

  invalidate(): void {
    this.generation++
    this.pending = undefined
  }

  whenIdle(callback: () => void): void {
    if (this.running) this.onIdle = callback
    else callback()
  }

  private async drain(): Promise<void> {
    this.running = true
    while (this.pending) {
      const { request, generation } = this.pending
      this.pending = undefined
      const { width, height } = request
      const ctx = this.staging.getContext('2d')
      if (!ctx) break
      if (this.staging.width !== width) this.staging.width = width
      if (this.staging.height !== height) this.staging.height = height
      try {
        await request.paint(ctx)
        if (generation !== this.generation) continue
        if (this.canvas.width !== width) this.canvas.width = width
        if (this.canvas.height !== height) this.canvas.height = height
        this.canvas.getContext('2d')?.drawImage(this.staging, 0, 0)
        this.canvas.dataset.frame = String(request.frame)
      } catch (error) {
        if (generation === this.generation) this.onError(error)
      }
    }
    this.running = false
    this.onIdle?.()
    this.onIdle = undefined
  }
}
