import { spawn } from 'node:child_process'
import { once } from 'node:events'

import { guardStream, writeChunk } from '../src/pipe'

/** A child that exits at once without reading stdin, like FFmpeg that failed or was killed. */
async function exitedReader() {
  const child = spawn(process.execPath, ['-e', 'process.exit(1)'])
  await once(child, 'exit')
  return child
}

it('a chunk reaches a reader that is reading', async () => {
  const child = spawn(process.execPath, ['-e', 'process.stdin.resume()'])
  guardStream(child.stdin)
  await expect(writeChunk(child.stdin, new Uint8Array(1024))).resolves.toBeUndefined()
  child.kill()
})

it('a reader that has exited rejects the write instead of crashing the service', async () => {
  const child = await exitedReader()
  guardStream(child.stdin) // without it, the EPIPE 'error' event is an uncaught exception
  const chunk = new Uint8Array(4 * 1024 * 1024) // larger than the pipe buffer
  await expect(writeChunk(child.stdin, chunk).then(() => writeChunk(child.stdin, chunk))).rejects.toThrow()
  await new Promise((resolve) => setImmediate(resolve)) // let a late 'error' event fire
})

it('a closed input rejects right away', async () => {
  const child = await exitedReader()
  guardStream(child.stdin)
  child.stdin.destroy()
  await expect(writeChunk(child.stdin, new Uint8Array(1))).rejects.toThrow('closed')
})
