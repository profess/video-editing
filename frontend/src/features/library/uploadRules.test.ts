import { acceptAttribute, checkFile, extensionOf, formatBytes } from './uploadRules'

const rules = { max_bytes: 10, extensions: ['mp4', 'mkv', 'mts'], label: 'Examples' }

it.each(['pdf', 'doc', 'docx', 'txt', 'zip', 'jpg', 'jpeg', 'png', 'gif', 'heic', 'PDF'])(
  'blocks known non-media extension %s',
  (extension) => {
    expect(checkFile(new File(['x'], `file.${extension}`), rules)).toEqual({ ok: false, reason: 'not_media' })
  },
)

it.each(['clip.final.MOV', '.env', 'recording', 'recording.unknown'])(
  'allows %s at the byte limit',
  (name) => {
    expect(checkFile(new File(['0123456789'], name), rules)).toEqual({ ok: true })
  },
)

it('checks bytes first and extracts the last extension', () => {
  expect(checkFile(new File(['01234567890'], 'large.pdf'), rules)).toEqual({ ok: false, reason: 'too_large' })
  expect(extensionOf('clip.final.MOV')).toBe('mov')
  expect(extensionOf('.env')).toBeNull()
})

it('lists both MIME wildcards and the configured extensions', () => {
  expect(acceptAttribute(rules)).toBe('video/*,audio/*,.mp4,.mkv,.mts')
})

it.each([
  [2 * 1024 ** 3, '2 GB'],
  [1.5 * 1024 ** 3, '1.5 GB'],
  [1.96 * 1024 ** 3, '2 GB'],
  [500 * 1024 ** 2, '500 MB'],
  [512, '0.5 KB'],
])('formats %s bytes as %s', (bytes, label) => expect(formatBytes(bytes)).toBe(label))
