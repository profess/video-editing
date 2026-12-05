import type { UploadRules } from '@/shared/api/types'

const KNOWN_NOT_MEDIA = ['pdf', 'doc', 'docx', 'txt', 'zip', 'jpg', 'jpeg', 'png', 'gif', 'heic']

export function extensionOf(name: string): string | null {
  const dot = name.lastIndexOf('.')
  return dot > 0 ? name.slice(dot + 1).toLowerCase() : null
}

export function checkFile(
  file: File,
  rules: UploadRules,
): { ok: true } | { ok: false; reason: 'too_large' | 'not_media' } {
  if (file.size > rules.max_bytes) return { ok: false, reason: 'too_large' }
  if (KNOWN_NOT_MEDIA.includes(extensionOf(file.name) ?? '')) return { ok: false, reason: 'not_media' }
  return { ok: true }
}

export function acceptAttribute(rules: UploadRules): string {
  return ['video/*', 'audio/*', ...rules.extensions.map((extension) => '.' + extension)].join(',')
}

export function formatBytes(bytes: number): string {
  const units = [
    { size: 1024 ** 3, label: 'GB' },
    { size: 1024 ** 2, label: 'MB' },
  ]
  const unit = units.find(({ size }) => bytes >= size) ?? { size: 1024, label: 'KB' }
  return `${Math.round((bytes / unit.size) * 10) / 10} ${unit.label}`
}
