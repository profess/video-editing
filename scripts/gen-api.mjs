import { writeFile } from 'node:fs/promises'
import openapiTS, { astToString } from 'openapi-typescript'

const url = new URL('/openapi.json', process.env.API_URL ?? 'http://localhost:8000')
const schema = astToString(await openapiTS(url, { defaultNonNullable: false }))
await Promise.all([
  writeFile(new URL('../frontend/src/shared/api/schema.d.ts', import.meta.url), schema),
  writeFile(new URL('../compositor/src/schema.d.ts', import.meta.url), schema),
])
