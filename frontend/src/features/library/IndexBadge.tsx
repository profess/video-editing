import { useMutation, useQueryClient } from '@tanstack/react-query'
import { LoaderCircleIcon, RotateCwIcon } from 'lucide-react'
import { toast } from 'sonner'

import { api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'
import type { Asset } from '@/shared/api/types'
import { Badge } from '@/shared/ui/badge'
import { Button } from '@/shared/ui/button'
import { Tooltip, TooltipContent, TooltipTrigger } from '@/shared/ui/tooltip'

import { describeIndex, indexState } from './indexState'

/** The asset's footage index status (what the agent can see), with Retry on failure. */
export function IndexBadge({ projectId, asset }: { projectId: string; asset: Asset }) {
  const queryClient = useQueryClient()
  const retry = useMutation({
    mutationFn: () =>
      unwrap(api.POST('/assets/{asset_id}/analyze', { params: { path: { asset_id: asset.id } } })),
    onSuccess: () => queryClient.invalidateQueries({ queryKey: queryKeys.assets(projectId) }),
    onError: (error) => toast.error(`Could not retry indexing: ${error.message}`),
  })
  const state = indexState(asset.analysis)

  return (
    <span className="inline-flex items-center gap-0.5">
      <Tooltip>
        <TooltipTrigger asChild>
          <Badge
            variant={state === 'failed' ? 'destructive' : 'outline'}
            className="gap-0.5 px-1 py-0 text-[10px]"
            aria-label={`Footage index: ${describeIndex(asset.analysis)}`}
          >
            {state === 'indexing' && <LoaderCircleIcon className="size-2.5 animate-spin" />}
            {state === 'indexing' ? 'Indexing…' : state === 'indexed' ? 'Indexed' : 'Index failed'}
          </Badge>
        </TooltipTrigger>
        <TooltipContent>{describeIndex(asset.analysis)}</TooltipContent>
      </Tooltip>
      {state === 'failed' && (
        <Button
          size="icon-xs"
          variant="ghost"
          aria-label={`Retry indexing ${asset.original_filename}`}
          disabled={retry.isPending}
          onClick={() => retry.mutate()}
        >
          <RotateCwIcon />
        </Button>
      )}
    </span>
  )
}
