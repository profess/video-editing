import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query'

import { api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'

export function useHealth() {
  return useQuery({
    queryKey: queryKeys.health(),
    queryFn: () => unwrap(api.GET('/health')),
    refetchInterval: 15_000,
    retry: false,
  })
}

export function useProjects() {
  return useQuery({
    queryKey: queryKeys.projects(),
    queryFn: () => unwrap(api.GET('/projects')),
  })
}

export interface NewProject {
  name: string
  width: number
  height: number
  fps: number
}

export function useCreateProject() {
  const queryClient = useQueryClient()
  return useMutation({
    mutationFn: (body: NewProject) => unwrap(api.POST('/projects', { body })),
    onSuccess: (project) => {
      queryClient.setQueryData(queryKeys.project(project.id), project)
      void queryClient.invalidateQueries({ queryKey: queryKeys.projects() })
    },
  })
}

export function useDeleteProject() {
  const queryClient = useQueryClient()
  return useMutation({
    mutationFn: (projectId: string) =>
      unwrap(api.DELETE('/projects/{project_id}', { params: { path: { project_id: projectId } } })),
    onSuccess: () => queryClient.invalidateQueries({ queryKey: queryKeys.projects() }),
  })
}
