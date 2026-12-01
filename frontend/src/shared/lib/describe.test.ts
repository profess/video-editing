import { describeOperation } from './describe'

it.each([
  ['split_clip', { at_ms: 10000 }, 'Split a clip at 0:10'],
  ['delete_clip', { ripple: true }, 'Deleted a clip and closed the gap'],
  ['delete_clip', { ripple: false }, 'Deleted a clip'],
  ['move_clip', { timeline_start_ms: 0, insert: true }, 'Moved a clip to 0:00 (insert)'],
  ['trim_clip', { source_in_ms: 5000, ripple: true }, 'Trimmed a clip (in 0:05), ripple'],
  ['add_text', { text: 'Intro', timeline_start_ms: 0 }, 'Added text "Intro" at 0:00'],
  ['update_text', { text: 'Welcome' }, 'Changed text to "Welcome"'],
  ['add_clip', {}, 'Added a clip at the end'],
  ['explode', {}, 'explode'],
])('%s %o -> %s', (name, params, expected) => {
  expect(describeOperation(name, params)).toBe(expected)
})
