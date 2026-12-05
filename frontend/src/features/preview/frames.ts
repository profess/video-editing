import { durationFrames, frameAt, type ProjectDocument } from '@editor/compositor'

export function previewFrame(doc: ProjectDocument, ms: number): number {
  const duration = durationFrames(doc)
  return duration > 0 ? Math.min(duration - 1, Math.max(0, frameAt(ms, doc.settings.fps))) : -1
}
