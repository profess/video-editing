// Local HTTP server for the spike: serves the page, mp4box, and fixtures; collects uploads
// (binary POST bodies) from the page into files. The page fetch()es binary data here instead of
// passing base64 through the DevTools protocol (plan 07-0 §2).
import { createReadStream, createWriteStream, existsSync, statSync } from 'node:fs'
import { createServer } from 'node:http'
import { extname, join, normalize } from 'node:path'

const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.mp4': 'video/mp4', '.wav': 'audio/wav' }
const ROOTS = { '/page/': '/spike/page/', '/lib/': '/spike/node_modules/mp4box/dist/', '/fixtures/': '/work/fixtures/' }

export function startServer({ port = 8123, onUpload = () => {}, outDir = '/work/out' } = {}) {
  const server = createServer((req, res) => {
    const url = new URL(req.url, 'http://localhost')
    if (req.method === 'POST' && url.pathname.startsWith('/upload/')) {
      const name = url.pathname.slice('/upload/'.length).replace(/[^\w.-]/g, '')
      const append = url.searchParams.get('append') === '1'
      const file = createWriteStream(join(outDir, name), { flags: append ? 'a' : 'w' })
      req.pipe(file)
      file.on('finish', () => { res.writeHead(204).end(); onUpload(name) })
      return
    }
    if (req.method === 'POST' && url.pathname === '/log') {
      let body = ''; req.on('data', (c) => (body += c)); req.on('end', () => { console.log('[page]', body); res.writeHead(204).end() })
      return
    }
    for (const [prefix, dir] of Object.entries(ROOTS)) {
      if (!url.pathname.startsWith(prefix)) continue
      const path = normalize(join(dir, url.pathname.slice(prefix.length)))
      if (!path.startsWith(dir) || !existsSync(path)) break
      res.writeHead(200, { 'content-type': TYPES[extname(path)] ?? 'application/octet-stream', 'content-length': statSync(path).size })
      createReadStream(path).pipe(res)
      return
    }
    res.writeHead(404).end()
  })
  return new Promise((resolve) => server.listen(port, () => resolve(server)))
}
