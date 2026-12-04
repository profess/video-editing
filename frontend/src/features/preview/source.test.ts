import { asset, s } from '@/test/builders'

import { previewSrc } from './source'

const withProxy = (status: 'pending' | 'running' | 'ready' | 'failed') =>
  asset('a1', s(5), { media: { proxy: status, intermediate: 'pending' } })

it.each([
  ['ready', '/assets/a1/proxy'],
  ['pending', '/assets/a1/file'],
  ['running', '/assets/a1/file'],
  ['failed', '/assets/a1/file'],
] as const)('a %s proxy plays %s', (status, path) => {
  expect(previewSrc(withProxy(status), 'a1')).toMatch(new RegExp(`${path}$`))
})

it('an unknown asset plays its original', () => {
  expect(previewSrc(undefined, 'a1')).toMatch(/\/assets\/a1\/file$/)
})
