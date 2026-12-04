import { PeakSampler } from '../src/memory'

/** A reader that returns the given readings in order (the last one repeats). */
const readings = (...values: (number | null)[]) => {
  let i = 0
  return async () => values[Math.min(i++, values.length - 1)] ?? null
}

it.each([
  ['the highest reading of this render', [300, 900, 400], 900],
  ['null outside a cgroup v2 container', [null, null], null],
  ['the readings it got when some fail', [null, 500, null], 500],
])('the peak is %s', async (_, values, peak) => {
  const sampler = new PeakSampler(readings(...values))
  for (let i = 0; i < values.length - 1; i++) await sampler.sample()
  expect(await sampler.stop()).toBe(peak)
})
