/** Writing the page's encoded video into FFmpeg's stdin without risking the whole service.
 *
 * If FFmpeg exits or is killed (e.g. by the OOM killer) while chunks are still arriving, its
 * stdin emits EPIPE as an 'error' event; with no listener Node throws it and the renderer
 * process dies, taking every render with it. `guardStream` adds that listener once;
 * `writeChunk` turns the failure into a rejected promise for this render only. */
import type { Writable } from 'node:stream'

/** Keep a stream's errors from crashing the process (the write that failed reports them). */
export function guardStream(stream: Writable): void {
  stream.on('error', () => undefined)
}

/** Write one chunk; resolves once it is handed to the reader (backpressure), rejects if the
 * reader has gone away. */
export function writeChunk(stream: Writable, chunk: Uint8Array): Promise<void> {
  return new Promise((resolve, reject) => {
    if (stream.destroyed || stream.writableEnded) return reject(new Error('the reader has closed its input'))
    stream.write(chunk, (err) => (err ? reject(err) : resolve()))
  })
}
