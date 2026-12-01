import { createBrowserRouter } from 'react-router'

import { ProjectsPage } from '@/features/projects'

import { RouteError } from './RouteError'

export const router = createBrowserRouter([
  { path: '/', element: <ProjectsPage />, errorElement: <RouteError /> },
  {
    path: '/projects/:projectId',
    // The editor is most of the bundle; load it only when a project is opened.
    lazy: async () => ({ Component: (await import('@/features/editor')).EditorPage }),
    hydrateFallbackElement: <div className="h-full bg-background" aria-busy="true" />,
    errorElement: <RouteError />,
  },
])
