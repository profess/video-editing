import { useQueryClient } from '@tanstack/react-query'
import { useCallback, useRef, useState } from 'react'
import { toast } from 'sonner'

import { ApiError } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'
import { uploadAsset } from '@/shared/api/upload'

export const MAX_PARALLEL_UPLOADS = 3

export interface UploadItem {
  id: string
  name: string
  progress: number
  status: 'queued' | 'uploading' | 'processing'
}

/** Friendly message for an upload failure. */
export function uploadErrorMessage(error: unknown): string {
  if (error instanceof ApiError) {
    if (error.code === 'file_too_large') return 'is larger than the 2 GB limit'
    if (error.code === 'unsupported_media') return 'is not a video the server can read'
    return error.message
  }
  return 'could not be uploaded'
}

/** Upload files with progress, at most MAX_PARALLEL_UPLOADS at a time. */
export function useUploads(projectId: string) {
  const queryClient = useQueryClient()
  const [items, setItems] = useState<UploadItem[]>([])
  const queue = useRef<{ id: string; file: File }[]>([])
  const running = useRef(0)

  const update = (id: string, patch: Partial<UploadItem>) =>
    setItems((prev) => prev.map((item) => (item.id === id ? { ...item, ...patch } : item)))

  const pump = useCallback(() => {
    while (running.current < MAX_PARALLEL_UPLOADS && queue.current.length > 0) {
      const next = queue.current.shift()!
      running.current += 1
      update(next.id, { status: 'uploading' })
      uploadAsset(projectId, next.file, (fraction) =>
        update(next.id, fraction >= 1 ? { progress: 1, status: 'processing' } : { progress: fraction }),
      )
        .then(() => {
          void queryClient.invalidateQueries({ queryKey: queryKeys.assets(projectId) })
          toast.success(`${next.file.name} uploaded`)
        })
        .catch((error: unknown) => toast.error(`${next.file.name} ${uploadErrorMessage(error)}`))
        .finally(() => {
          running.current -= 1
          setItems((prev) => prev.filter((item) => item.id !== next.id))
          pump()
        })
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [projectId, queryClient])

  const add = (files: Iterable<File>) => {
    const added = [...files].map((file) => ({ id: crypto.randomUUID(), file }))
    if (added.length === 0) return
    queue.current.push(...added)
    setItems((prev) => [
      ...prev,
      ...added.map(({ id, file }) => ({ id, name: file.name, progress: 0, status: 'queued' as const })),
    ])
    pump()
  }

  return { items, add }
}
