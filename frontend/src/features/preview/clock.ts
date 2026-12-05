/** Anchor project time to the audio clock and freeze it across buffering. */
export class PlaybackClock {
  private readonly now: () => number
  private base = 0
  private since: number | null = null

  constructor(now: () => number) {
    this.now = now
  }

  start(ms: number): void {
    this.base = ms
    this.resume()
  }

  ms(): number {
    return this.base + (this.since === null ? 0 : this.now() - this.since)
  }

  hold(): void {
    this.base = this.ms()
    this.since = null
  }

  resume(): void {
    this.since = this.now()
  }
}
