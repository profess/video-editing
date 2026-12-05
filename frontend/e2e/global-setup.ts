/** Generate deterministic FFmpeg media in the backend image and write it to the shared data volume. */
import { execFileSync } from 'node:child_process'
import { existsSync } from 'node:fs'
import path from 'node:path'

export const FIXTURE_DIRECTORY = path.resolve(import.meta.dirname, '../../data/e2e')
export const FIXTURE = path.join(FIXTURE_DIRECTORY, 'clip.mp4')

export function inBackend(args: string[], capture = false): Buffer {
  const project = process.env.E2E_COMPOSE_PROJECT
  const override = process.env.E2E_COMPOSE_OVERRIDE
  return execFileSync(
    'docker',
    [
      'compose',
      ...(project ? ['-p', project] : []),
      ...(override ? ['-f', 'docker-compose.yml', '-f', override] : []),
      'exec',
      '-T',
      'backend',
      ...args,
    ],
    {
      cwd: path.resolve(import.meta.dirname, '../..'),
      stdio: capture ? ['ignore', 'pipe', 'inherit'] : 'inherit',
    },
  )
}

export default function globalSetup(): void {
  if (!existsSync(FIXTURE)) {
    inBackend([
      'sh',
      '-c',
      'mkdir -p /data/e2e && ffmpeg -v error -y -f lavfi -i testsrc2=s=1280x720:r=30:d=6 ' +
        '-f lavfi -i sine=frequency=440:duration=6 -c:v libx264 -pix_fmt yuv420p -c:a aac -shortest /data/e2e/clip.mp4',
    ])
  }
  inBackend(['python', '-m', 'tests.support.make_e2e_media', '/data/e2e'])
}
