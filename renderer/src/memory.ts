/** Peak memory of one render (plans/07-a2 §2.5, `stats.peak_memory_bytes`).
 *
 * cgroup v2's `memory.peak` covers the container's whole life and cannot be reset before
 * Linux 6.12 (Docker Desktop runs 6.10), so after the first render it no longer says anything
 * about the current one. Instead the render samples `memory.current` while it runs. */
import { readFile } from 'node:fs/promises'

export type MemoryReader = () => Promise<number | null>

/** The container's current memory use (includes page cache and /dev/shm), or null outside a
 * cgroup v2 container. */
export const readCgroupMemory: MemoryReader = async () => {
  try {
    const value = Number((await readFile('/sys/fs/cgroup/memory.current', 'utf8')).trim())
    return Number.isFinite(value) ? value : null
  } catch {
    return null
  }
}

export class PeakSampler {
  peak: number | null = null
  private timer: ReturnType<typeof setInterval> | null = null

  constructor(
    private readonly read: MemoryReader = readCgroupMemory,
    private readonly intervalMs = 250,
  ) {}

  start(): void {
    void this.sample()
    this.timer = setInterval(() => void this.sample(), this.intervalMs)
    this.timer.unref()
  }

  /** Stop sampling (after one last sample) and return the peak. */
  async stop(): Promise<number | null> {
    if (this.timer) clearInterval(this.timer)
    this.timer = null
    await this.sample()
    return this.peak
  }

  async sample(): Promise<void> {
    const value = await this.read()
    if (value !== null) this.peak = Math.max(this.peak ?? 0, value)
  }
}
