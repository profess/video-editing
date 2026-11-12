import { formatShort, formatTime, frameAt, minDuration, parseTime, snapToFrame } from './time'

describe('frameAt (matches the backend renderer)', () => {
  it.each([
    [0, 60, 0],
    [1000, 60, 60],
    [16, 60, 1],
    [8, 60, 0],
    [9, 60, 1],
    [12000, 24, 288],
    [4, 240, 1],
  ])('%i ms at %i fps is frame %i', (ms, fps, frame) => {
    expect(frameAt(ms, fps)).toBe(frame)
  })
})

describe('snapToFrame / minDuration', () => {
  it.each([
    [1000, 60, 1000],
    [1009, 60, 1017],
    [1007, 60, 1000],
    [10, 30, 0],
  ])('snaps %i ms at %i fps to %i', (ms, fps, expected) => {
    expect(snapToFrame(ms, fps)).toBe(expected)
  })

  it.each([
    [60, 17],
    [120, 9],
    [240, 5],
    [24, 42],
  ])('one frame at %i fps lasts at least %i ms', (fps, ms) => {
    expect(minDuration(fps)).toBe(ms)
  })
})

describe('formatting', () => {
  it.each([
    [0, '0:00.000', '0:00'],
    [12345, '0:12.345', '0:12.345'],
    [12500, '0:12.500', '0:12.5'],
    [62000, '1:02.000', '1:02'],
    [10000, '0:10.000', '0:10'],
  ])('%i ms -> %s / %s', (ms, full, short) => {
    expect(formatTime(ms)).toBe(full)
    expect(formatShort(ms)).toBe(short)
  })
})

describe('parseTime', () => {
  it.each([
    ['0:12', 12000],
    ['1:02.5', 62500],
    ['12.5', 12500],
    ['12.5s', 12500],
    [' 3 ', 3000],
    ['0:12.345', 12345],
  ])('parses %j as %i ms', (text, ms) => {
    expect(parseTime(text)).toBe(ms)
  })

  it.each(['', 'abc', '1:75', '-3', '1:2:3'])('rejects %j', (text) => {
    expect(parseTime(text)).toBeNull()
  })
})
