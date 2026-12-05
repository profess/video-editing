import type { ProjectDocument, Track } from '@/shared/api/types'
import { asset, project, s } from '@/test/builders'

import { diffDocuments, type DocumentChange } from './diffDocuments'

const A1 = asset('a1', s(15))
const A2 = asset('a2', s(20))

const base = () =>
  project()
    .clip('c1', A1)
    .clip('c2', A2)
    .text('t1', 'Intro', { at: 0, dur: s(3) })

/** Add tracks the A4 timeline doesn't draw: a second video track (above the main one) and a
 * second overlay track below the default (last) one. */
function withHiddenTracks(doc: ProjectDocument, upperClips: string[], lowerTexts: string[]): ProjectDocument {
  const upper: Track = {
    id: 'v2',
    kind: 'video',
    hidden: false,
    muted: false,
    name: 'Upper',
    locked: false,
    sync_lock: true,
    clips: upperClips.map((id, i) => ({
      id,
      asset_id: 'a1',
      timeline_start_ms: i * 1000,
      source_in_ms: 0,
      source_out_ms: 1000,
    })),
  }
  const lowerOverlay: Track = {
    id: 'o0',
    kind: 'overlay',
    hidden: false,
    name: 'Lower',
    locked: false,
    sync_lock: true,
    items: lowerTexts.map((id) => ({
      kind: 'text' as const,
      id,
      text: id,
      timeline_start_ms: 0,
      duration_ms: 1000,
      style: { font_size: 64, color: '#FFFFFF', position: 'bottom' as const, background: false },
    })),
  }
  const [main, overlay] = doc.tracks
  return { ...doc, tracks: [main!, upper, lowerOverlay, overlay!] }
}

type Row = Pick<DocumentChange, 'id' | 'change' | 'alsoMoved' | 'track' | 'hidden'>
const row = (id: string, change: DocumentChange['change'], track: string, extra: Partial<Row> = {}): Row => ({
  id,
  change,
  alsoMoved: false,
  track,
  hidden: false,
  ...extra,
})

it.each<[string, ProjectDocument, ProjectDocument, Row[]]>([
  ['identical documents', base().build().doc, base().build().doc, []],
  [
    'a split creates the right half and changes the left',
    base().build().doc,
    project()
      .clip('c1', A1, { src: [0, s(10)] })
      .clip('n1', A1, { src: [s(10), s(15)] })
      .clip('c2', A2)
      .text('t1', 'Intro', { at: 0, dur: s(3) })
      .build().doc,
    [row('c1', 'changed', 'Video 1'), row('n1', 'created', 'Video 1')],
  ],
  [
    'a ripple delete removes one clip and moves the next',
    base().build().doc,
    project()
      .clip('c2', A2)
      .text('t1', 'Intro', { at: 0, dur: s(3) })
      .build().doc,
    [row('c2', 'moved', 'Video 1'), row('c1', 'removed', 'Video 1')],
  ],
  [
    'a trimmed clip that also moved is changed, moved',
    base().build().doc,
    project()
      .clip('c2', A2, { src: [s(1), s(20)] })
      .text('t1', 'Intro', { at: 0, dur: s(3) })
      .build().doc,
    [row('c2', 'changed', 'Video 1', { alsoMoved: true }), row('c1', 'removed', 'Video 1')],
  ],
  [
    'retitled text is changed',
    base().build().doc,
    project()
      .clip('c1', A1)
      .clip('c2', A2)
      .text('t1', 'Welcome', { at: 0, dur: s(3) })
      .build().doc,
    [row('t1', 'changed', 'Overlay 1')],
  ],
  [
    'items on tracks the timeline does not draw are tagged hidden',
    withHiddenTracks(base().build().doc, ['u1'], ['x1']),
    withHiddenTracks(base().build().doc, ['u2'], []),
    [
      row('u2', 'created', 'Video 2', { hidden: true }),
      row('u1', 'removed', 'Video 2', { hidden: true }),
      row('x1', 'removed', 'Overlay 1', { hidden: true }),
    ],
  ],
  [
    'the default overlay track is counted after hidden ones',
    withHiddenTracks(base().build().doc, [], []),
    withHiddenTracks(project().clip('c1', A1).clip('c2', A2).build().doc, [], []),
    [row('t1', 'removed', 'Overlay 2')],
  ],
])('%s', (_, before, after, expected) => {
  const rows = diffDocuments(before, after).map(({ id, change, alsoMoved, track, hidden }) => ({
    id,
    change,
    alsoMoved,
    track,
    hidden,
  }))
  expect(rows).toEqual(expected)
})

it('compares the proposal’s own documents, so a stale review lists the same changes', () => {
  const before = base().build().doc
  const after = project().clip('c2', A2).build().doc
  // Whatever the saved project is now, only before/after are compared.
  expect(diffDocuments(before, after).map((c) => [c.id, c.change])).toEqual([
    ['c2', 'moved'],
    ['c1', 'removed'],
    ['t1', 'removed'],
  ])
})
