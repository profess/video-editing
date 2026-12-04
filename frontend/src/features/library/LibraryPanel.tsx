import { FileVideoIcon, MusicIcon, PlusIcon, UploadIcon, VolumeXIcon } from 'lucide-react'
import { useRef, useState, type DragEvent } from 'react'

import { useAssets, useEditorStore } from '@/features/editor/model'
import { ASSET_DRAG_TYPE, useTimelineActions } from '@/features/timeline'
import type { Asset } from '@/shared/api/types'
import { formatShort } from '@/shared/lib/time'
import { cn } from '@/shared/lib/utils'
import { Badge } from '@/shared/ui/badge'
import { Button } from '@/shared/ui/button'
import { Progress } from '@/shared/ui/progress'
import { ScrollArea } from '@/shared/ui/scroll-area'
import { Skeleton } from '@/shared/ui/skeleton'

import { IndexBadge } from './IndexBadge'
import { useUploads } from './useUploads'

const isFileDrag = (event: DragEvent) => event.dataTransfer.types.includes('Files')

export function LibraryPanel({ projectId }: { projectId: string }) {
  const assets = useAssets(projectId)
  const uploads = useUploads(projectId)
  const input = useRef<HTMLInputElement>(null)
  const [dragOver, setDragOver] = useState(false)

  const onDrop = (event: DragEvent<HTMLDivElement>) => {
    if (!isFileDrag(event)) return
    event.preventDefault()
    setDragOver(false)
    uploads.add(event.dataTransfer.files)
  }

  return (
    <div
      className={cn('flex h-full flex-col', dragOver && 'bg-primary/5 ring-2 ring-primary ring-inset')}
      onDragOver={(event) => {
        if (!isFileDrag(event)) return
        event.preventDefault()
        setDragOver(true)
      }}
      onDragLeave={() => setDragOver(false)}
      onDrop={onDrop}
    >
      <div className="flex items-center justify-between border-b px-3 py-2">
        <h2 className="text-sm font-medium">Media</h2>
        <Button size="xs" variant="outline" onClick={() => input.current?.click()}>
          <UploadIcon /> Upload
        </Button>
        <input
          ref={input}
          type="file"
          accept="video/*"
          multiple
          hidden
          aria-label="Upload video files"
          onChange={(event) => {
            if (event.target.files) uploads.add(event.target.files)
            event.target.value = ''
          }}
        />
      </div>
      <ScrollArea className="min-h-0 flex-1">
        <div className="flex flex-col gap-2 p-3">
          {uploads.items.map((item) => (
            <div key={item.id} className="rounded-md border p-2 text-xs">
              <div className="mb-1.5 flex justify-between gap-2">
                <span className="truncate">{item.name}</span>
                <span className="shrink-0 text-muted-foreground">
                  {item.status === 'processing' ? 'processing…' : `${Math.round(item.progress * 100)}%`}
                </span>
              </div>
              <Progress value={item.progress * 100} />
            </div>
          ))}
          {assets.isPending ? (
            <Skeleton className="h-16" />
          ) : assets.data?.length === 0 && uploads.items.length === 0 ? (
            <button
              type="button"
              onClick={() => input.current?.click()}
              className="flex flex-col items-center gap-2 rounded-lg border border-dashed p-6 text-center text-xs text-muted-foreground hover:bg-accent/40"
            >
              <UploadIcon className="size-5" />
              Drop video files here or click to upload
            </button>
          ) : (
            assets.data?.map((asset) => <AssetRow key={asset.id} projectId={projectId} asset={asset} />)
          )}
        </div>
      </ScrollArea>
    </div>
  )
}

function AssetRow({ projectId, asset }: { projectId: string; asset: Asset }) {
  const { addClip } = useTimelineActions(projectId)
  return (
    <div
      draggable
      onDragStart={(event) => {
        event.dataTransfer.setData(ASSET_DRAG_TYPE, asset.id)
        event.dataTransfer.effectAllowed = 'copy'
        useEditorStore.getState().setAssetDrag({ assetId: asset.id, durationMs: asset.duration_ms })
      }}
      onDragEnd={() => {
        const { dragPreview, setDragPreview, setAssetDrag } = useEditorStore.getState()
        setAssetDrag(null)
        if (dragPreview?.kind === 'asset') setDragPreview(null)
      }}
      className="group flex cursor-grab items-center gap-2 rounded-md border bg-card p-2 text-xs active:cursor-grabbing"
      aria-label={`Asset ${asset.original_filename}`}
    >
      {asset.has_video ? (
        <FileVideoIcon role="img" aria-label="Video" className="size-4 shrink-0 text-muted-foreground" />
      ) : (
        <MusicIcon role="img" aria-label="Audio only" className="size-4 shrink-0 text-muted-foreground" />
      )}
      <div className="min-w-0 flex-1">
        <p className="truncate font-medium">{asset.original_filename}</p>
        <p className="flex items-center gap-1.5 text-muted-foreground">
          {formatShort(asset.duration_ms)} ·{' '}
          {asset.has_video ? `${asset.width}×${asset.height} · ${Math.round(asset.fps)} fps` : 'audio only'}
          {!asset.has_audio && (
            <Badge variant="outline" className="gap-0.5 px-1 py-0 text-[10px]">
              <VolumeXIcon className="size-2.5" /> silent
            </Badge>
          )}
        </p>
        <p className="mt-1">
          <IndexBadge projectId={projectId} asset={asset} />
        </p>
      </div>
      <Button
        size="icon-xs"
        variant="ghost"
        aria-label={`Add ${asset.original_filename} to the timeline`}
        className="opacity-0 group-hover:opacity-100 focus-visible:opacity-100"
        onClick={() => void addClip(asset.id)}
      >
        <PlusIcon />
      </Button>
    </div>
  )
}
