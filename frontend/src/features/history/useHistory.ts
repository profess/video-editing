import { useQuery } from '@tanstack/react-query'

import { api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'

/** The project's undo groups, newest last (`applied: false` = undone). */
export function useHistory(projectId: string) {
  return useQuery({
    queryKey: queryKeys.history(projectId),
    queryFn: () =>
      unwrap(api.GET('/projects/{project_id}/history', { params: { path: { project_id: projectId } } })),
  })
}
