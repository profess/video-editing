import { useQuery } from '@tanstack/react-query'

import { api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'

export function useUploadRules() {
  return useQuery({
    queryKey: queryKeys.uploadRules(),
    queryFn: () => unwrap(api.GET('/upload-rules')),
    staleTime: Infinity,
    gcTime: Infinity,
  })
}
