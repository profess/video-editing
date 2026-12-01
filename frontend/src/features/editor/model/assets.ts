import { useQuery } from '@tanstack/react-query'

import { api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'
import type { Asset } from '@/shared/api/types'

const INDEX_POLL_MS = 2000

const busy = (statuses: Record<string, string>) =>
  Object.values(statuses).some((status) => status === 'pending' || status === 'running')

/** Any footage index layer or derived media layer (proxy, intermediate) still being built. */
const indexing = (assets: Asset[] | undefined) =>
  (assets ?? []).some((asset) => busy(asset.analysis) || busy(asset.media))

/** The project's media library, also used to label clips and drive the preview. Polls while
 * any asset's footage index or derived media is still being built, so index badges and the
 * preview's proxy switch update on their own. */
export function useAssets(projectId: string) {
  return useQuery({
    queryKey: queryKeys.assets(projectId),
    queryFn: () =>
      unwrap(api.GET('/projects/{project_id}/assets', { params: { path: { project_id: projectId } } })),
    refetchInterval: (query) => (indexing(query.state.data) ? INDEX_POLL_MS : false),
  })
}
