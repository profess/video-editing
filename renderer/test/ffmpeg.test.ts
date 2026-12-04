import { codecFor, muxArgs } from '../src/ffmpeg'

it.each([
  [1920, 1080, 30, 'avc1.640028'],
  [1920, 1080, 60, 'avc1.64002A'],
  [1920, 1080, 120, 'avc1.640033'],
  [3840, 2160, 30, 'avc1.640033'],
  [3840, 2160, 60, 'avc1.640034'],
  [1920, 1080, 240, 'avc1.640034'],
])('codecFor(%i×%i@%i) = %s', (w, h, fps, codec) => {
  expect(codecFor(w, h, fps)).toBe(codec)
})

it('muxArgs reads video from stdin at the project rate and converts to TV range', () => {
  const args = muxArgs(60, 360, '/tmp/a.wav', '/tmp/o.mp4')
  const after = (flag: string) => args[args.indexOf(flag) + 1]
  expect(args.slice(args.indexOf('-f'), args.indexOf('-f') + 6)).toEqual(['-f', 'h264', '-r', '60', '-i', 'pipe:0'])
  expect(after('-vf')).toBe('scale=in_range=pc:out_range=tv,format=yuv420p')
  expect(after('-frames:v')).toBe('360')
  expect(after('-color_range')).toBe('tv')
  expect(args.at(-1)).toBe('/tmp/o.mp4')
})
