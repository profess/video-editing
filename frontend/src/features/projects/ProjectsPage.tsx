import { FilmIcon, Trash2Icon } from 'lucide-react'
import { Link } from 'react-router'
import { toast } from 'sonner'

import type { ProjectSummary } from '@/shared/api/types'
import {
  AlertDialog,
  AlertDialogAction,
  AlertDialogCancel,
  AlertDialogContent,
  AlertDialogDescription,
  AlertDialogFooter,
  AlertDialogHeader,
  AlertDialogTitle,
  AlertDialogTrigger,
} from '@/shared/ui/alert-dialog'
import { Button } from '@/shared/ui/button'
import { Card, CardAction, CardDescription, CardHeader, CardTitle } from '@/shared/ui/card'
import { Skeleton } from '@/shared/ui/skeleton'

import { useDeleteProject, useHealth, useProjects } from './api'
import { CreateProjectDialog } from './CreateProjectDialog'

export function ProjectsPage() {
  const projects = useProjects()
  return (
    <div className="mx-auto flex min-h-full max-w-6xl flex-col gap-8 p-8">
      <header className="flex items-center justify-between gap-4">
        <div className="flex items-center gap-3">
          <FilmIcon className="size-6 text-primary" />
          <h1 className="text-2xl font-semibold tracking-tight">Projects</h1>
          <ConnectionStatus />
        </div>
        <CreateProjectDialog />
      </header>

      {projects.isPending ? (
        <div className="grid grid-cols-[repeat(auto-fill,minmax(16rem,1fr))] gap-4">
          {Array.from({ length: 3 }, (_, i) => (
            <Skeleton key={i} className="h-28" />
          ))}
        </div>
      ) : projects.isError ? (
        <p className="text-sm text-destructive">Could not load projects: {projects.error.message}</p>
      ) : projects.data.length === 0 ? (
        <div className="flex flex-col items-center gap-2 rounded-xl border border-dashed p-16 text-center">
          <p className="font-medium">No projects yet</p>
          <p className="text-sm text-muted-foreground">Create one to start editing.</p>
        </div>
      ) : (
        <ul className="grid grid-cols-[repeat(auto-fill,minmax(16rem,1fr))] gap-4">
          {projects.data.map((project) => (
            <li key={project.id}>
              <ProjectCard project={project} />
            </li>
          ))}
        </ul>
      )}
    </div>
  )
}

function ProjectCard({ project }: { project: ProjectSummary }) {
  const deleteProject = useDeleteProject()
  return (
    <Card className="relative transition-colors hover:bg-accent/40">
      <CardHeader>
        <CardTitle>
          <Link to={`/projects/${project.id}`} className="after:absolute after:inset-0">
            {project.name}
          </Link>
        </CardTitle>
        <CardDescription>Updated {new Date(project.updated_at + 'Z').toLocaleString()}</CardDescription>
        <CardAction className="relative z-10">
          <AlertDialog>
            <AlertDialogTrigger asChild>
              <Button variant="ghost" size="icon-sm" aria-label={`Delete ${project.name}`}>
                <Trash2Icon />
              </Button>
            </AlertDialogTrigger>
            <AlertDialogContent>
              <AlertDialogHeader>
                <AlertDialogTitle>Delete “{project.name}”?</AlertDialogTitle>
                <AlertDialogDescription>
                  This deletes the project, its media, and its exports. It cannot be undone.
                </AlertDialogDescription>
              </AlertDialogHeader>
              <AlertDialogFooter>
                <AlertDialogCancel>Cancel</AlertDialogCancel>
                <AlertDialogAction
                  variant="destructive"
                  onClick={() =>
                    deleteProject.mutate(project.id, {
                      onError: (error) => toast.error(error.message),
                    })
                  }
                >
                  Delete
                </AlertDialogAction>
              </AlertDialogFooter>
            </AlertDialogContent>
          </AlertDialog>
        </CardAction>
      </CardHeader>
    </Card>
  )
}

function ConnectionStatus() {
  const health = useHealth()
  const ok = health.isSuccess
  return (
    <span className="flex items-center gap-1.5 text-xs text-muted-foreground" aria-live="polite">
      <span className={`size-2 rounded-full ${ok ? 'bg-emerald-500' : 'bg-destructive'}`} />
      {health.isPending ? 'connecting…' : ok ? 'connected' : 'backend unreachable'}
    </span>
  )
}
