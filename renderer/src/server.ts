/** The renderer service's HTTP API (plans/07-a2 §2.5) and the page's same-origin endpoints:
 * the page, the font, the job, media proxied from the backend, and uploads. */
import { randomUUID } from 'node:crypto'
import { createReadStream, existsSync } from 'node:fs'
import { createServer, type IncomingMessage, type ServerResponse } from 'node:http'
import { dirname, join } from 'node:path'
import { Readable } from 'node:stream'
import { pipeline } from 'node:stream/promises'
import { fileURLToPath } from 'node:url'

import { Render, RenderFailure } from './render'
import { validateRequest } from './validate'

const PORT = Number(process.env.PORT ?? 8300)
const ORIGIN = `http://127.0.0.1:${PORT}`
const MIN_FREE = Number(process.env.RENDER_MIN_FREE_BYTES ?? 2 * 1024 ** 3)
const MAX_DURATION_MS = Number(process.env.RENDER_MAX_DURATION_MS ?? 600_000)
const FONT = process.env.FONT_FILE ?? fileURLToPath(import.meta.resolve('@editor/compositor/DejaVuSans.ttf'))
const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..')
const KEEP_MS = 60 * 60 * 1000

const renders = new Map<string, Render>()
const busy = () => [...renders.values()].some((r) => r.status === 'running')

function json(res: ServerResponse, status: number, body: unknown): void {
  res.writeHead(status, { 'content-type': 'application/json' }).end(JSON.stringify(body))
}

async function readBody(req: IncomingMessage): Promise<Buffer> {
  const parts: Buffer[] = []
  for await (const chunk of req) parts.push(chunk as Buffer)
  return Buffer.concat(parts)
}

function sendFile(res: ServerResponse, path: string, type: string): void {
  if (!existsSync(path)) return void res.writeHead(404).end()
  res.writeHead(200, { 'content-type': type })
  createReadStream(path).pipe(res)
}

/** Stream a backend media URL to the page, passing Range through. */
async function proxy(req: IncomingMessage, res: ServerResponse, url: string): Promise<void> {
  const range = req.headers.range
  const upstream = await fetch(url, range ? { headers: { range } } : {})
  const headers: Record<string, string> = {}
  for (const key of ['content-type', 'content-length', 'content-range', 'accept-ranges']) {
    const value = upstream.headers.get(key)
    if (value) headers[key] = value
  }
  res.writeHead(upstream.status, headers)
  if (upstream.body) await pipeline(Readable.fromWeb(upstream.body as never), res)
  else res.end()
}

function view(render: Render) {
  return {
    status: render.status,
    progress: Number(render.progress.toFixed(4)),
    ...(render.error ? { error: render.error } : {}),
    ...(render.stats ? { stats: render.stats } : {}),
  }
}

async function handle(req: IncomingMessage, res: ServerResponse): Promise<void> {
  const url = new URL(req.url ?? '/', ORIGIN)
  const parts = url.pathname.split('/').filter(Boolean)
  const method = req.method ?? 'GET'

  if (method === 'GET' && url.pathname === '/health') return json(res, 200, { status: 'ok' })
  if (method === 'POST' && url.pathname === '/renders') {
    if (busy()) return json(res, 409, { error: { code: 'busy', message: 'a render is running' } })
    let body: unknown
    try {
      body = JSON.parse((await readBody(req)).toString())
    } catch {
      return json(res, 400, { error: { code: 'invalid_request', message: 'body is not JSON' } })
    }
    const result = validateRequest(body, MAX_DURATION_MS)
    if (!result.ok) return json(res, 400, { error: { code: result.code, message: result.message } })
    const render = new Render(randomUUID(), result.request, ORIGIN, MIN_FREE)
    renders.set(render.id, render)
    void render.run()
    return json(res, 202, { render_id: render.id })
  }
  if (parts[0] === 'renders' && parts[1]) {
    const render = renders.get(parts[1])
    if (!render) return json(res, 404, { error: { code: 'not_found', message: 'no such render' } })
    if (method === 'GET') return json(res, 200, view(render))
    if (method === 'DELETE') {
      await render.cancel()
      return void res.writeHead(204).end()
    }
  }

  // The page's own endpoints (same origin, so no CORS).
  if (method === 'GET' && url.pathname === '/page/index.html') return sendFile(res, join(ROOT, 'page/index.html'), 'text/html')
  if (method === 'GET' && url.pathname === '/page/page.js') return sendFile(res, join(ROOT, 'dist/page.js'), 'text/javascript')
  if (method === 'GET' && url.pathname === '/fonts/DejaVuSans.ttf') return sendFile(res, FONT, 'font/ttf')
  const render = parts[1] ? renders.get(parts[1]) : undefined
  if (parts[0] === 'job' && render && method === 'GET') return json(res, 200, render.job())
  if (parts[0] === 'media' && render && parts[2] && (parts[3] === 'video' || parts[3] === 'audio')) {
    const target = render.mediaUrl(parts[2], parts[3])
    if (!target) return void res.writeHead(404).end()
    return proxy(req, res, target)
  }
  if (parts[0] === 'upload' && render && method === 'POST') {
    const body = await readBody(req)
    try {
      if (parts[2] === 'audio') await render.receiveAudio(body)
      else if (parts[2] === 'video') await render.receiveVideo(body)
      else return void res.writeHead(404).end()
    } catch (err) {
      const message = err instanceof RenderFailure ? err.message : String(err)
      return json(res, 409, { error: { code: 'encode_failed', message } })
    }
    return void res.writeHead(204).end()
  }
  if (parts[0] === 'progress' && render && method === 'POST') {
    const text = (await readBody(req)).toString()
    if (text !== 'audio') render.reportFrames(Number(text))
    return void res.writeHead(204).end()
  }
  if (parts[0] === 'log' && method === 'POST') {
    console.log(`[page] ${(await readBody(req)).toString()}`)
    return void res.writeHead(204).end()
  }
  json(res, 404, { error: { code: 'not_found', message: url.pathname } })
}

setInterval(() => {
  for (const [id, render] of renders) {
    if (render.finishedAt !== null && Date.now() - render.finishedAt > KEEP_MS) renders.delete(id)
  }
}, 60_000).unref()

createServer((req, res) => {
  handle(req, res).catch((err) => {
    console.error(err)
    if (!res.headersSent) json(res, 500, { error: { code: 'internal', message: String(err) } })
  })
}).listen(PORT, () => console.log(`renderer listening on ${PORT}`))
