import { useQuery } from '@tanstack/react-query'

import { api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'
import type { Asset } from '@/shared/api/types'

const INDEX_POLL_MS = 2000

const indexing = (assets: Asset[] | undefined) =>
  (assets ?? []).some((asset) =>
    Object.values(asset.analysis).some((status) => status === 'pending' || status === 'running'),
  )

/** The project's media library, also used to label clips and drive the preview. Polls while
 * any asset's footage index is still being built, so index badges update on their own. */
export function useAssets(projectId: string) {
  return useQuery({
    queryKey: queryKeys.assets(projectId),
    queryFn: () =>
      unwrap(api.GET('/projects/{project_id}/assets', { params: { path: { project_id: projectId } } })),
    refetchInterval: (query) => (indexing(query.state.data) ? INDEX_POLL_MS : false),
  })
}
