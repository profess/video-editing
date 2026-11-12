import { ApiError } from '@/shared/api/client'

import { uploadErrorMessage } from './useUploads'

it.each([
  [new ApiError(413, 'file_too_large', 'x'), 'is larger than the 2 GB limit'],
  [new ApiError(415, 'unsupported_media', 'x'), 'is not a video the server can read'],
  [new ApiError(500, 'internal_error', 'Server exploded'), 'Server exploded'],
  [new Error('boom'), 'could not be uploaded'],
])('%o -> %s', (error, message) => {
  expect(uploadErrorMessage(error)).toBe(message)
})
