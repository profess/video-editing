import { useQuery } from '@tanstack/react-query'

import { api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'
import type { Job } from '@/shared/api/types'

export const JOB_POLL_MS = 1000

export const isJobActive = (job: Job | undefined): boolean =>
  job?.status === 'queued' || job?.status === 'running'

/** Poll a background job (agent or export) every second until it finishes. */
export function useJob(jobId: string | null) {
  return useQuery({
    queryKey: queryKeys.job(jobId ?? 'none'),
    queryFn: () => unwrap(api.GET('/jobs/{job_id}', { params: { path: { job_id: jobId! } } })),
    enabled: jobId !== null,
    refetchInterval: (query) => (isJobActive(query.state.data) || !query.state.data ? JOB_POLL_MS : false),
  })
}

export function useProjectJobs(projectId: string) {
  return useQuery({
    queryKey: queryKeys.jobs(projectId),
    queryFn: () =>
      unwrap(api.GET('/projects/{project_id}/jobs', { params: { path: { project_id: projectId } } })),
  })
}
