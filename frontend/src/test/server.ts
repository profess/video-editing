/**
 * MSW server standing in for the backend in component tests, plus a fake project backend
 * that records every committed operation group (for `expectCommitted`).
 */
import { http, HttpResponse } from 'msw'
import { setupServer } from 'msw/node'

import type { Asset, Job, Operation, Project, ProjectDocument, UploadRules } from '@/shared/api/types'

import { projectResponse } from './builders'

export const API = 'http://localhost/api'
export const server = setupServer()

export interface FakeBackend {
  /** Operation groups committed through POST /operations, in order. */
  committed: Operation[][]
  /** base_version sent with each commit. */
  baseVersions: number[]
  project: () => Project
}

/**
 * Serve a project and its assets. Commits are recorded and answered with version + 1 and the
 * unchanged document (tests assert on what was sent, not on server-side editing). Pass
 * `respond` to return an error instead.
 */
export function fakeBackend(
  doc: ProjectDocument,
  assets: Asset[],
  options: { version?: number; respond?: () => Response; uploadRules?: UploadRules } = {},
): FakeBackend {
  let project = projectResponse(doc, options.version ?? 1)
  const backend: FakeBackend = { committed: [], baseVersions: [], project: () => project }
  server.use(
    http.get(`${API}/upload-rules`, () =>
      HttpResponse.json(
        options.uploadRules ?? {
          max_bytes: 2 * 1024 ** 3,
          extensions: ['mp4', 'mov'],
          label: 'MP4, MOV',
        },
      ),
    ),
    http.get(`${API}/projects/:id`, () => HttpResponse.json(project)),
    http.get(`${API}/projects/:id/assets`, () => HttpResponse.json(assets)),
    http.get(`${API}/projects/:id/history`, () => HttpResponse.json([])),
    http.get(`${API}/projects/:id/jobs`, () => HttpResponse.json([])),
    http.post(`${API}/projects/:id/operations`, async ({ request }) => {
      const body = (await request.json()) as { base_version: number; operations: Operation[] }
      backend.committed.push(body.operations)
      backend.baseVersions.push(body.base_version)
      if (options.respond) return options.respond()
      project = { ...project, version: project.version + 1 }
      return HttpResponse.json({
        version: project.version,
        document: project.document,
        results: body.operations.map((o) => ({ op: o.op, created_ids: [] })),
      })
    }),
  )
  return backend
}

export function apiError(status: number, code: string, message: string, details = {}): Response {
  return HttpResponse.json({ error: { code, message, details } }, { status })
}

export function job(overrides: Partial<Job> & Pick<Job, 'id' | 'status'>): Job {
  return {
    project_id: 'p1',
    kind: 'agent',
    progress: null,
    result: null,
    error: null,
    created_at: '2026-11-11T00:00:00',
    started_at: null,
    finished_at: null,
    ...overrides,
  }
}
