/**
 * Test DSL mirroring the backend's `project().clip().gap().text()` builder.
 *
 *   const { doc, assets } = project()
 *     .clip('c1', asset('a1', s(15)))
 *     .gap(s(5))
 *     .clip('c2', asset('a2', s(20)), { src: [s(2), s(12)] })
 *     .text('t1', 'Intro', { at: 0, dur: s(3) })
 *     .build()
 */
import type { Asset, Project, ProjectDocument, TextItem, TextStyle, VideoClip } from '@/shared/api/types'
import type { Ms } from '@/shared/lib/time'

export { s } from '@/shared/lib/time'

export function asset(id: string, durationMs: Ms, overrides: Partial<Asset> = {}): Asset {
  return {
    id,
    project_id: 'p1',
    original_filename: `${id}.mp4`,
    size_bytes: 1000,
    duration_ms: durationMs,
    width: 1920,
    height: 1080,
    fps: 30,
    has_audio: true,
    has_video: true,
    created_at: '2026-11-11T00:00:00',
    analysis: { silences: 'ready', transcript: 'ready', shots: 'ready', captions: 'ready' },
    media: { proxy: 'ready', intermediate: 'ready' },
    preview_facts: null, // plans/07-a4-0; read from A4 on
    ...overrides,
  }
}

/** An audio-only asset (music, voice-over; plans/07-a2 §2.2): no picture, so no size or rate. */
export function audioAsset(id: string, durationMs: Ms, overrides: Partial<Asset> = {}): Asset {
  return asset(id, durationMs, {
    original_filename: `${id}.m4a`,
    width: 0,
    height: 0,
    fps: 0,
    has_video: false,
    analysis: { silences: 'ready', transcript: 'ready', shots: 'skipped', captions: 'skipped' },
    ...overrides,
  })
}

const DEFAULT_STYLE: TextStyle = { font_size: 64, color: '#FFFFFF', position: 'bottom', background: false }

const byStart = <T extends { timeline_start_ms: Ms }>(items: T[]) =>
  items.toSorted((a, b) => a.timeline_start_ms - b.timeline_start_ms)

class ProjectBuilder {
  private clips: VideoClip[] = []
  private texts: TextItem[] = []
  private assets = new Map<string, Asset>()
  private cursor: Ms = 0
  private readonly settings: ProjectDocument['settings']

  constructor(settings: ProjectDocument['settings']) {
    this.settings = settings
  }

  clip(id: string, source: Asset, options: { src?: [Ms, Ms]; at?: Ms } = {}): this {
    this.assets.set(source.id, source)
    const [sourceIn, sourceOut] = options.src ?? [0, source.duration_ms]
    const start = options.at ?? this.cursor
    this.clips.push({
      id,
      asset_id: source.id,
      timeline_start_ms: start,
      source_in_ms: sourceIn,
      source_out_ms: sourceOut,
    })
    this.cursor = start + sourceOut - sourceIn
    return this
  }

  gap(durationMs: Ms): this {
    this.cursor += durationMs
    return this
  }

  text(id: string, text: string, options: { at: Ms; dur: Ms } & Partial<TextStyle>): this {
    const { at, dur, ...style } = options
    this.texts.push({
      kind: 'text',
      id,
      text,
      timeline_start_ms: at,
      duration_ms: dur,
      style: { ...DEFAULT_STYLE, ...style },
    })
    return this
  }

  build(): { doc: ProjectDocument; assets: Asset[] } {
    return {
      doc: {
        schema_version: 2,
        settings: this.settings,
        tracks: [
          {
            id: 'video',
            kind: 'video',
            hidden: false,
            muted: false,
            name: 'Main',
            locked: false,
            sync_lock: true,
            clips: byStart(this.clips),
          },
          {
            id: 'text',
            kind: 'overlay',
            hidden: false,
            name: 'Text',
            locked: false,
            sync_lock: true,
            items: byStart(this.texts),
          },
        ],
      },
      assets: [...this.assets.values()],
    }
  }
}

export function project(settings: Partial<ProjectDocument['settings']> = {}): ProjectBuilder {
  return new ProjectBuilder({ width: 1920, height: 1080, fps: 60, ...settings })
}

/** Wrap a document as the API's project response. */
export function projectResponse(doc: ProjectDocument, version = 1, id = 'p1'): Project {
  return {
    id,
    name: 'Test project',
    version,
    document: doc,
    created_at: '2026-11-11T00:00:00',
    updated_at: '2026-11-11T00:00:00',
  }
}
