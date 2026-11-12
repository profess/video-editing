import { useQuery } from '@tanstack/react-query'

import { api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'

/** The project's media library, also used to label clips and drive the preview. */
export function useAssets(projectId: string) {
  return useQuery({
    queryKey: queryKeys.assets(projectId),
    queryFn: () =>
      unwrap(api.GET('/projects/{project_id}/assets', { params: { path: { project_id: projectId } } })),
  })
}
