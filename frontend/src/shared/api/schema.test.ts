/// <reference types="node" />

import { readFileSync } from 'node:fs'

import { it, expect } from 'vitest'

const read = (path: string) => readFileSync(new URL(path, import.meta.url), 'utf8')

it('keeps both generated schema copies identical (npm run gen:api)', () => {
  expect(read('./schema.d.ts')).toBe(read('../../../../compositor/src/schema.d.ts'))
})
