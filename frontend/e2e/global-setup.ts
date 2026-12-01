/**
 * Generates the e2e media fixture with FFmpeg inside the backend container (the host may not
 * have FFmpeg). ./data is mounted at /data, so the file lands in ../data/e2e/ on the host.
 */
import { execFileSync } from 'node:child_process'
import { existsSync } from 'node:fs'
import path from 'node:path'

export const FIXTURE = path.resolve(import.meta.dirname, '../../data/e2e/clip.mp4')

export default function globalSetup(): void {
  if (existsSync(FIXTURE)) return
  execFileSync(
    'docker',
    [
      'compose',
      'exec',
      '-T',
      'backend',
      'sh',
      '-c',
      'mkdir -p /data/e2e && ffmpeg -v error -y -f lavfi -i testsrc2=s=1280x720:r=30:d=6 ' +
        '-f lavfi -i sine=frequency=440:duration=6 -c:v libx264 -pix_fmt yuv420p -c:a aac -shortest /data/e2e/clip.mp4',
    ],
    { cwd: path.resolve(import.meta.dirname, '../..'), stdio: 'inherit' },
  )
}
