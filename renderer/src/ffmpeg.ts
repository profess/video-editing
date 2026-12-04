/** Pure FFmpeg/encoder choices for a render (plans/07-a2 §2.5). */

/** H.264 levels: [codec suffix, max macroblocks per second, max frame size in macroblocks]. */
const LEVELS: [string, number, number][] = [
  ['28', 245_760, 8_192], // 4.0
  ['2A', 522_240, 8_704], // 4.2
  ['33', 983_040, 36_864], // 5.1
  ['34', 2_073_600, 36_864], // 5.2
]

/** The smallest H.264 High level that fits the output size and rate. */
export function codecFor(width: number, height: number, fps: number): string {
  const frameMbs = Math.ceil(width / 16) * Math.ceil(height / 16)
  const level = LEVELS.find(([, mbps, fs]) => frameMbs <= fs && frameMbs * fps <= mbps)
  if (!level) throw new Error(`no H.264 level fits ${width}x${height}@${fps}`)
  return `avc1.6400${level[0]}`
}

/** One FFmpeg pass: in-page H.264 (full range, Annex B on stdin) + the mixed float WAV →
 * TV-range BT.709 H.264 + AAC MP4 (phase 0 lessons 2 and 3). */
export function muxArgs(fps: number, frames: number, audioPath: string, outPath: string): string[] {
  return [
    '-nostdin', '-v', 'error', '-y',
    '-f', 'h264', '-r', String(fps), '-i', 'pipe:0',
    '-i', audioPath,
    '-map', '0:v', '-map', '1:a',
    '-vf', 'scale=in_range=pc:out_range=tv,format=yuv420p',
    '-c:v', 'libx264', '-crf', '18', '-profile:v', 'high',
    '-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'bt709', '-color_range', 'tv',
    '-c:a', 'aac', '-b:a', '192k', '-ar', '48000', '-ac', '2',
    '-frames:v', String(frames),
    '-movflags', '+faststart', outPath,
  ]
}
