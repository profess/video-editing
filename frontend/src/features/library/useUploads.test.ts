import { ApiError } from '@/shared/api/client'

import { uploadErrorMessage } from './useUploads'

it.each([
  [
    new ApiError(413, 'file_too_large', 'x', { max_bytes: 500 * 1024 ** 2 }),
    'is larger than the 500 MB limit',
  ],
  [new ApiError(413, 'file_too_large', 'x'), 'is larger than the upload limit'],
  [new ApiError(415, 'unsupported_media', 'x'), "isn't a file the server can read"],
  [new ApiError(415, 'unsupported_media', 'x', { reason: 'unknown' }), "isn't a file the server can read"],
  [new ApiError(415, 'unsupported_media', 'x', { reason: 'empty' }), 'is empty'],
  [new ApiError(415, 'unsupported_media', 'x', { reason: 'unreadable' }), "couldn't be read; is it damaged?"],
  [new ApiError(415, 'unsupported_media', 'x', { reason: 'no_media_stream' }), 'has no video or audio track'],
  [
    new ApiError(415, 'unsupported_media', 'x', { reason: 'no_dimensions' }),
    'has a video track with no picture size',
  ],
  [
    new ApiError(415, 'unsupported_media', 'x', { reason: 'no_frame_rate' }),
    'has a video track with no frame rate',
  ],
  [new ApiError(415, 'unsupported_media', 'x', { reason: 'no_duration' }), 'has no length'],
  [new ApiError(500, 'internal_error', 'Server exploded'), 'Server exploded'],
  [new Error('boom'), 'could not be uploaded'],
])('%o -> %s', (error, message) => {
  expect(uploadErrorMessage(error)).toBe(message)
})
