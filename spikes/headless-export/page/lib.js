// Demuxing (mp4box.js) and WebCodecs helpers shared by the probe and the render page.

/** Demux the first video track of an MP4: codec string, decoder config, and samples as chunks. */
export async function demux(url) {
  const buffer = await (await fetch(url)).arrayBuffer()
  return new Promise((resolve, reject) => {
    const file = MP4Box.createFile()
    const samples = []
    let track
    file.onError = reject
    file.onReady = (info) => {
      track = info.videoTracks[0]
      file.setExtractionOptions(track.id, null, { nbSamples: Infinity })
      file.start()
    }
    file.onSamples = (_id, _user, batch) => samples.push(...batch)
    buffer.fileStart = 0
    file.appendBuffer(buffer)
    file.flush()
    const entry = file.getTrackById(track.id).mdia.minf.stbl.stsd.entries[0]
    const box = entry.avcC || entry.hvcC
    let description
    if (box) {
      const stream = new DataStream(undefined, 0, DataStream.BIG_ENDIAN)
      box.write(stream)
      description = new Uint8Array(stream.buffer, 8) // skip the box header
    }
    const config = {
      codec: track.codec,
      codedWidth: track.video.width,
      codedHeight: track.video.height,
      ...(description ? { description } : {}),
    }
    const chunks = samples.map(
      (s) =>
        new EncodedVideoChunk({
          type: s.is_sync ? 'key' : 'delta',
          timestamp: Math.round((s.cts * 1e6) / s.timescale),
          duration: Math.round((s.duration * 1e6) / s.timescale),
          data: s.data,
        }),
    )
    resolve({ codec: track.codec, config, chunks })
  })
}

export async function log(message) {
  await fetch('/log', { method: 'POST', body: typeof message === 'string' ? message : JSON.stringify(message) })
}

/** Decode every chunk; return frame count and timestamps (C4). */
export async function decodeAll({ config, chunks }) {
  const support = await VideoDecoder.isConfigSupported(config)
  if (!support.supported) return { supported: false }
  const timestamps = []
  let error = null
  const decoder = new VideoDecoder({
    output: (frame) => {
      timestamps.push(frame.timestamp)
      frame.close()
    },
    error: (e) => (error = String(e)),
  })
  decoder.configure(config)
  const started = performance.now()
  for (const chunk of chunks) decoder.decode(chunk)
  await decoder.flush().catch((e) => (error = String(e)))
  decoder.close()
  return { supported: true, frames: timestamps.length, ms: Math.round(performance.now() - started), error, firstUs: timestamps.slice(0, 3) }
}
