/**
 * The only module that talks to the network. Wraps openapi-fetch and normalizes every
 * error body (`{"error": {code, message, details}}`) into an ApiError.
 */
import createClient from 'openapi-fetch'

import type { paths } from './schema'

export const API_BASE: string = import.meta.env.VITE_API_BASE ?? '/api'

// Resolve fetch at call time (not at import), so test interceptors and polyfills apply.
export const api = createClient<paths>({ baseUrl: API_BASE, fetch: (request) => globalThis.fetch(request) })

export class ApiError extends Error {
  readonly status: number
  readonly code: string
  readonly details: Record<string, unknown>

  constructor(status: number, code: string, message: string, details: Record<string, unknown> = {}) {
    super(message)
    this.name = 'ApiError'
    this.status = status
    this.code = code
    this.details = details
  }
}

interface ErrorBody {
  error?: { code?: string; message?: string; details?: Record<string, unknown> }
}

export function toApiError(status: number, body: unknown): ApiError {
  const error = (body as ErrorBody | undefined)?.error
  return new ApiError(
    status,
    error?.code ?? 'http_error',
    error?.message ?? `Request failed (${status})`,
    error?.details ?? {},
  )
}

/** Await an openapi-fetch call and return its data, or throw an ApiError. */
export async function unwrap<T>(
  call: Promise<{ data?: T; error?: unknown; response: Response }>,
): Promise<T> {
  let result: { data?: T; error?: unknown; response: Response }
  try {
    result = await call
  } catch (cause) {
    throw new ApiError(0, 'network_error', 'Cannot reach the server', { cause: String(cause) })
  }
  if (result.error !== undefined || !result.response.ok) {
    throw toApiError(result.response.status, result.error)
  }
  return result.data as T
}

export const assetFileUrl = (assetId: string): string => `${API_BASE}/assets/${assetId}/file`
/** The asset's low-res preview copy (plan 07-a3); exists once `asset.media.proxy` is ready. */
export const assetProxyUrl = (assetId: string): string => `${API_BASE}/assets/${assetId}/proxy`
export const exportDownloadUrl = (jobId: string): string => `${API_BASE}/jobs/${jobId}/output`
