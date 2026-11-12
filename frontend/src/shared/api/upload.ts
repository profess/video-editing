/**
 * Asset upload with progress. fetch() has no upload progress events, so this one call
 * uses XMLHttpRequest.
 */
import { API_BASE, ApiError, toApiError } from './client'
import type { Asset } from './types'

export function uploadAsset(
  projectId: string,
  file: File,
  onProgress: (fraction: number) => void,
  signal?: AbortSignal,
): Promise<Asset> {
  return new Promise((resolve, reject) => {
    const xhr = new XMLHttpRequest()
    xhr.open('POST', `${API_BASE}/projects/${projectId}/assets`)
    xhr.responseType = 'json'
    xhr.upload.addEventListener('progress', (event) => {
      if (event.lengthComputable) onProgress(event.loaded / event.total)
    })
    xhr.addEventListener('load', () => {
      if (xhr.status >= 200 && xhr.status < 300) resolve(xhr.response as Asset)
      else reject(toApiError(xhr.status, xhr.response))
    })
    xhr.addEventListener('error', () =>
      reject(new ApiError(0, 'network_error', 'Upload failed: cannot reach the server')),
    )
    xhr.addEventListener('abort', () => reject(new ApiError(0, 'aborted', 'Upload cancelled')))
    signal?.addEventListener('abort', () => xhr.abort())
    const form = new FormData()
    form.append('file', file)
    xhr.send(form)
  })
}
