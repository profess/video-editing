// Writes src/capabilities.json from the backend's GET /capabilities (plans/07-a2 §2.7).
import { writeFileSync } from 'node:fs'

const base = process.env.API_URL ?? 'http://localhost:8000'
const response = await fetch(`${base}/capabilities`)
if (!response.ok) throw new Error(`GET /capabilities answered ${response.status}`)
const body = await response.json()
const sorted = Object.fromEntries(Object.keys(body).sort().map((k) => [k, body[k]]))
writeFileSync(new URL('../src/capabilities.json', import.meta.url), JSON.stringify(sorted, null, 2) + '\n')
console.log('wrote src/capabilities.json')
