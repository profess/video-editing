/** Every TanStack Query key in one place, so invalidation never guesses. */
export const queryKeys = {
  uploadRules: () => ['upload-rules'] as const,
  health: () => ['health'] as const,
  projects: () => ['projects'] as const,
  project: (id: string) => ['projects', id] as const,
  assets: (projectId: string) => ['projects', projectId, 'assets'] as const,
  history: (projectId: string) => ['projects', projectId, 'history'] as const,
  jobs: (projectId: string) => ['projects', projectId, 'jobs'] as const,
  job: (id: string) => ['jobs', id] as const,
}
