import { useMutation, useQueryClient } from '@tanstack/react-query'
import { DownloadIcon, FileVideoIcon, Loader2Icon } from 'lucide-react'
import { useEffect, useState } from 'react'
import { toast } from 'sonner'

import { isJobActive, useEditorStore, useJob, useProject, useProjectJobs } from '@/features/editor/model'
import { api, exportDownloadUrl, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'
import { documentDuration, type Job } from '@/shared/api/types'
import { formatShort } from '@/shared/lib/time'
import { Button } from '@/shared/ui/button'
import {
  Dialog,
  DialogContent,
  DialogDescription,
  DialogHeader,
  DialogTitle,
  DialogTrigger,
} from '@/shared/ui/dialog'
import { Progress } from '@/shared/ui/progress'
import { Separator } from '@/shared/ui/separator'
import { Tooltip, TooltipContent, TooltipTrigger } from '@/shared/ui/tooltip'

export function ExportDialog({ projectId }: { projectId: string }) {
  const project = useProject(projectId).data
  const queryClient = useQueryClient()
  const [jobId, setJobId] = useState<string | null>(null)
  const job = useJob(jobId).data
  const empty = !project || documentDuration(project.document) === 0
  // Export always renders the saved project, never an open agent proposal (plan 09 §4.3).
  const reviewOpen = useEditorStore((s) => s.openReviewJobId !== null)

  const start = useMutation({
    mutationFn: () =>
      unwrap(
        api.POST('/projects/{project_id}/exports', {
          params: { path: { project_id: projectId } },
          body: { base_version: project!.version },
        }),
      ),
    onSuccess: ({ job_id }) => setJobId(job_id),
    onError: (error) => toast.error(error.message),
  })

  useEffect(() => {
    if (job && !isJobActive(job)) {
      void queryClient.invalidateQueries({ queryKey: queryKeys.jobs(projectId) })
      if (job.status === 'failed') toast.error(`Export failed: ${job.error?.message ?? 'unknown error'}`)
    }
  }, [job, projectId, queryClient])

  const trigger = (
    <Button size="sm" disabled={empty}>
      <FileVideoIcon /> Export
    </Button>
  )

  return (
    <Dialog>
      {empty ? (
        <Tooltip>
          <TooltipTrigger asChild>
            <span tabIndex={0}>{trigger}</span>
          </TooltipTrigger>
          <TooltipContent>Add a clip or text first</TooltipContent>
        </Tooltip>
      ) : (
        <DialogTrigger asChild>{trigger}</DialogTrigger>
      )}
      <DialogContent>
        <DialogHeader>
          <DialogTitle>Export video</DialogTitle>
          {project && (
            <DialogDescription>
              MP4 (H.264 + AAC) · {project.document.settings.width}×{project.document.settings.height} ·{' '}
              {project.document.settings.fps} fps · {formatShort(documentDuration(project.document))}
              {reviewOpen && ' · Exports the saved project, not the agent proposal under review.'}
            </DialogDescription>
          )}
        </DialogHeader>

        {job && isJobActive(job) ? (
          <div className="flex flex-col gap-2">
            <Progress value={(job.progress ?? 0) * 100} />
            <p className="text-xs text-muted-foreground">
              {job.status === 'queued'
                ? 'Waiting for the renderer…'
                : `Rendering… ${Math.round((job.progress ?? 0) * 100)}%`}
            </p>
          </div>
        ) : job?.status === 'succeeded' ? (
          <Button asChild>
            <a href={exportDownloadUrl(job.id)} download>
              <DownloadIcon /> Download MP4
            </a>
          </Button>
        ) : (
          <Button onClick={() => start.mutate()} disabled={start.isPending || empty}>
            {start.isPending ? <Loader2Icon className="animate-spin" /> : <FileVideoIcon />} Start export
          </Button>
        )}

        <Separator />
        <RecentExports projectId={projectId} />
      </DialogContent>
    </Dialog>
  )
}

function RecentExports({ projectId }: { projectId: string }) {
  const jobs = useProjectJobs(projectId).data ?? []
  const exports = jobs.filter((job: Job) => job.kind === 'export' && job.status === 'succeeded').slice(0, 5)
  if (exports.length === 0) return <p className="text-xs text-muted-foreground">No exports yet.</p>
  return (
    <ul className="flex flex-col gap-1 text-xs">
      {exports.map((job) => (
        <li key={job.id} className="flex items-center justify-between gap-2">
          <span className="text-muted-foreground">{new Date(job.created_at + 'Z').toLocaleString()}</span>
          <a className="text-primary hover:underline" href={exportDownloadUrl(job.id)} download>
            Download
          </a>
        </li>
      ))}
    </ul>
  )
}
