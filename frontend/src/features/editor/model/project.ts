/**
 * Server state for the open project, and the ONE way to change it.
 *
 * Every edit goes through `useEditProject().commit(operations)`: it sends the cached
 * `version` as `base_version`, and the response replaces the cached document. Edits, undo,
 * and redo share one mutation scope, so they run strictly one after another and never race
 * on the same base version.
 *
 * While an agent proposal is shown (`reviewView === 'proposed'`, plan 09 §4.3) the editor is
 * view-only: `commit()` and undo/redo refuse without sending anything. Applying the proposal
 * (`useApplyProposal`) is the one write allowed then, and it shares the same scope.
 */
import { useMutation, useQuery, useQueryClient, type QueryClient } from '@tanstack/react-query'
import { toast } from 'sonner'

import { ApiError, api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'
import type { Operation, OperationsResponse, Project, ProjectDocument } from '@/shared/api/types'

import { useEditorStore } from './store'

export function useProject(projectId: string) {
  return useQuery({
    queryKey: queryKeys.project(projectId),
    queryFn: () => unwrap(api.GET('/projects/{project_id}', { params: { path: { project_id: projectId } } })),
  })
}

/** Read the cached document. Only valid inside the editor, after the project has loaded. */
export function useProjectDocument(projectId: string): ProjectDocument | undefined {
  return useProject(projectId).data?.document
}

export const editScope = (projectId: string) => ({ id: `edit:${projectId}` })

export const VIEW_ONLY_MESSAGE = 'Switch to Current (agent panel) to edit'

/** The view-only guard (plan 09 §4.3, P9-i): true (and a toast) while a proposal is shown. */
function refusedInProposedView(): boolean {
  if (useEditorStore.getState().reviewView !== 'proposed') return false
  toast.info(VIEW_ONLY_MESSAGE)
  return true
}

function currentVersion(queryClient: QueryClient, projectId: string): number {
  const project = queryClient.getQueryData<Project>(queryKeys.project(projectId))
  if (!project) throw new ApiError(0, 'not_loaded', 'The project is not loaded yet')
  return project.version
}

function applyServerDocument(
  queryClient: QueryClient,
  projectId: string,
  version: number,
  document: ProjectDocument,
): void {
  queryClient.setQueryData<Project>(queryKeys.project(projectId), (old) =>
    old ? { ...old, version, document } : old,
  )
  void queryClient.invalidateQueries({ queryKey: queryKeys.history(projectId) })
}

/** Turn an edit failure into the right toast and cache action. */
export function reportEditError(queryClient: QueryClient, projectId: string, error: unknown): void {
  if (error instanceof ApiError && error.code === 'version_conflict') {
    void queryClient.invalidateQueries({ queryKey: queryKeys.project(projectId) })
    toast.warning('The project changed elsewhere, so your last edit was not applied.', {
      description: 'The latest version has been loaded.',
    })
    return
  }
  if (error instanceof ApiError && (error.code === 'nothing_to_undo' || error.code === 'nothing_to_redo')) {
    toast.info(error.code === 'nothing_to_undo' ? 'Nothing to undo' : 'Nothing to redo')
    return
  }
  if (error instanceof ApiError && error.details.rule === 'asset_has_no_video') {
    // Audio-only assets go on audio tracks, which the timeline can't show yet (plans/07-a2 §2.2).
    toast.error('Audio-only files can’t go on the video track.', {
      description: 'Audio tracks are coming to the timeline; until then this file can’t be placed.',
    })
    return
  }
  toast.error(error instanceof Error ? error.message : 'The edit failed')
}

export function useEditProject(projectId: string) {
  const queryClient = useQueryClient()
  const mutation = useMutation({
    scope: editScope(projectId),
    mutationFn: (operations: Operation[]) =>
      unwrap(
        api.POST('/projects/{project_id}/operations', {
          params: { path: { project_id: projectId } },
          body: { base_version: currentVersion(queryClient, projectId), operations },
        }),
      ),
    onSuccess: (result) => applyServerDocument(queryClient, projectId, result.version, result.document),
    onError: (error) => reportEditError(queryClient, projectId, error),
  })

  /** Apply a group of operations as one undo step. Resolves to the result, or null on failure. */
  const commit = async (operations: Operation[]): Promise<OperationsResponse | null> => {
    if (operations.length === 0 || refusedInProposedView()) return null
    try {
      return await mutation.mutateAsync(operations)
    } catch {
      return null // already reported
    }
  }

  return { commit, isPending: mutation.isPending }
}

export function useUndoRedo(projectId: string) {
  const queryClient = useQueryClient()
  const options = (direction: 'undo' | 'redo') => ({
    scope: editScope(projectId),
    mutationFn: () => {
      const request = {
        params: { path: { project_id: projectId } },
        body: { base_version: currentVersion(queryClient, projectId) },
      }
      return unwrap(
        direction === 'undo'
          ? api.POST('/projects/{project_id}/undo', request)
          : api.POST('/projects/{project_id}/redo', request),
      )
    },
    onSuccess: (result: { version: number; document: ProjectDocument }) =>
      applyServerDocument(queryClient, projectId, result.version, result.document),
    onError: (error: unknown) => reportEditError(queryClient, projectId, error),
  })
  const undo = useMutation(options('undo'))
  const redo = useMutation(options('redo'))
  return {
    undo: () => {
      if (!refusedInProposedView()) undo.mutate()
    },
    redo: () => {
      if (!refusedInProposedView()) redo.mutate()
    },
    isPending: undo.isPending || redo.isPending,
  }
}
