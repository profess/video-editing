import { useState } from 'react'

import {
  useAssets,
  useDisplayedDocument,
  useEditProject,
  useEditorStore,
  useIsProposedView,
} from '@/features/editor/model'
import {
  clipEnd,
  op,
  type OperationParams,
  type ProjectDocument,
  type TextItem,
  type TextStyle,
  type VideoClip,
} from '@/shared/api/types'
import { formatShort } from '@/shared/lib/time'
import { Label } from '@/shared/ui/label'
import { Separator } from '@/shared/ui/separator'
import { Slider } from '@/shared/ui/slider'
import { Switch } from '@/shared/ui/switch'
import { Textarea } from '@/shared/ui/textarea'
import { ToggleGroup, ToggleGroupItem } from '@/shared/ui/toggle-group'

import { ReadOnlyField, TimeField } from './fields'

export function Inspector({ projectId }: { projectId: string }) {
  const doc = useDisplayedDocument(projectId)
  const selection = useEditorStore((s) => s.selection)
  if (!doc) return null
  const clip =
    selection?.kind === 'clip'
      ? doc.tracks
          .flatMap((track) => (track.kind === 'overlay' ? [] : track.clips))
          .find((c) => c.id === selection.id)
      : undefined
  const text =
    selection?.kind === 'text'
      ? doc.tracks
          .flatMap((track) => (track.kind === 'overlay' ? track.items : []))
          .find((t) => t.id === selection.id)
      : undefined

  if (clip) return <ClipInspector projectId={projectId} doc={doc} clip={clip} />
  if (text) return <TextInspector key={text.id} projectId={projectId} doc={doc} item={text} />
  return (
    <div className="flex h-full flex-col gap-3 p-4 text-sm">
      <h3 className="font-medium">Project</h3>
      <ReadOnlyField label="Resolution" value={`${doc.settings.width}×${doc.settings.height}`} />
      <ReadOnlyField label="Frame rate" value={`${doc.settings.fps} fps`} />
      <p className="mt-2 text-xs text-muted-foreground">Select a clip or text item to edit its properties.</p>
    </div>
  )
}

function ClipInspector({
  projectId,
  doc,
  clip,
}: {
  projectId: string
  doc: ProjectDocument
  clip: VideoClip
}) {
  const asset = useAssets(projectId).data?.find((a) => a.id === clip.asset_id)
  const { commit } = useEditProject(projectId)
  // Read-only while a proposal is shown: values come from the proposed document (plan 09).
  const readOnly = useIsProposedView()
  const [ripple, setRipple] = useState(true)
  const fps = doc.settings.fps

  return (
    <div className="flex flex-col gap-4 p-4">
      <h3 className="text-sm font-medium">Clip</h3>
      <ReadOnlyField label="Source" value={asset?.original_filename ?? clip.asset_id} />
      {asset && (
        <ReadOnlyField
          label="Source facts"
          value={`${formatShort(asset.duration_ms)} · ${asset.width}×${asset.height} · ${Math.round(asset.fps)} fps`}
        />
      )}
      <Separator />
      <TimeField
        id="clip-start"
        label="Timeline start"
        value={clip.timeline_start_ms}
        fps={fps}
        disabled={readOnly}
        onCommit={(ms) => void commit([op('move_clip', { clip_id: clip.id, timeline_start_ms: ms })])}
      />
      <div className="grid grid-cols-2 gap-3">
        <TimeField
          id="clip-in"
          label="Source in"
          value={clip.source_in_ms}
          fps={fps}
          disabled={readOnly}
          onCommit={(ms) => void commit([op('trim_clip', { clip_id: clip.id, source_in_ms: ms, ripple })])}
        />
        <TimeField
          id="clip-out"
          label="Source out"
          value={clip.source_out_ms}
          fps={fps}
          disabled={readOnly}
          onCommit={(ms) => void commit([op('trim_clip', { clip_id: clip.id, source_out_ms: ms, ripple })])}
        />
      </div>
      <div className="flex items-center justify-between gap-2">
        <Label htmlFor="clip-ripple" className="text-xs">
          Ripple later items when trimming
        </Label>
        <Switch id="clip-ripple" checked={ripple} disabled={readOnly} onCheckedChange={setRipple} />
      </div>
      <p className="text-xs text-muted-foreground">
        On the timeline: {formatShort(clip.timeline_start_ms)} – {formatShort(clipEnd(clip))}
      </p>
    </div>
  )
}

function TextInspector({
  projectId,
  doc,
  item,
}: {
  projectId: string
  doc: ProjectDocument
  item: TextItem
}) {
  const { commit } = useEditProject(projectId)
  const readOnly = useIsProposedView()
  const fps = doc.settings.fps
  const [text, setText] = useState(item.text)
  const [fontSize, setFontSize] = useState(item.style.font_size)
  // Adopt server-side changes (undo, agent edits) while rendering, not in an effect.
  const [synced, setSynced] = useState({ text: item.text, fontSize: item.style.font_size })
  if (synced.text !== item.text || synced.fontSize !== item.style.font_size) {
    setSynced({ text: item.text, fontSize: item.style.font_size })
    setText(item.text)
    setFontSize(item.style.font_size)
  }

  const update = (params: Omit<OperationParams<'update_text'>, 'text_id'>) =>
    void commit([op('update_text', { text_id: item.id, ...params })])
  const updateStyle = (style: Partial<TextStyle>) => update({ style })

  return (
    <div className="flex flex-col gap-4 p-4">
      <h3 className="text-sm font-medium">Text</h3>
      <div className="grid gap-1.5">
        <Label htmlFor="text-content" className="text-xs text-muted-foreground">
          Content
        </Label>
        <Textarea
          id="text-content"
          value={text}
          readOnly={readOnly}
          maxLength={200}
          rows={3}
          onChange={(event) => setText(event.target.value)}
          onBlur={() => {
            if (text.trim() && text !== item.text) update({ text })
            else setText(item.text)
          }}
        />
      </div>
      <div className="grid grid-cols-2 gap-3">
        <TimeField
          id="text-start"
          label="Start"
          value={item.timeline_start_ms}
          fps={fps}
          disabled={readOnly}
          onCommit={(ms) => update({ timeline_start_ms: ms })}
        />
        <TimeField
          id="text-duration"
          label="Duration"
          value={item.duration_ms}
          fps={fps}
          disabled={readOnly}
          onCommit={(ms) => update({ duration_ms: ms })}
        />
      </div>
      <Separator />
      <div className="grid gap-2">
        <Label className="text-xs text-muted-foreground">Font size · {fontSize}px</Label>
        <Slider
          min={8}
          max={400}
          step={2}
          value={[fontSize]}
          disabled={readOnly}
          onValueChange={([value]) => setFontSize(value ?? fontSize)}
          onValueCommit={([value]) => value !== undefined && updateStyle({ font_size: value })}
          aria-label="Font size"
        />
      </div>
      <div className="grid gap-2">
        <Label className="text-xs text-muted-foreground">Position</Label>
        <ToggleGroup
          type="single"
          variant="outline"
          size="sm"
          disabled={readOnly}
          value={item.style.position ?? 'bottom'}
          onValueChange={(value) =>
            value && updateStyle({ position: value as NonNullable<TextStyle['position']> })
          }
        >
          <ToggleGroupItem value="top">Top</ToggleGroupItem>
          <ToggleGroupItem value="center">Center</ToggleGroupItem>
          <ToggleGroupItem value="bottom">Bottom</ToggleGroupItem>
        </ToggleGroup>
      </div>
      <div className="flex items-center justify-between gap-3">
        <Label htmlFor="text-color" className="text-xs text-muted-foreground">
          Color
        </Label>
        <input
          id="text-color"
          type="color"
          defaultValue={item.style.color ?? '#FFFFFF'}
          disabled={readOnly}
          key={item.style.color}
          className="h-7 w-12 cursor-pointer rounded border bg-transparent"
          onBlur={(event) => {
            const color = event.target.value.toUpperCase()
            if (color !== (item.style.color ?? '#FFFFFF').toUpperCase()) updateStyle({ color })
          }}
        />
      </div>
      <div className="flex items-center justify-between gap-3">
        <Label htmlFor="text-background" className="text-xs text-muted-foreground">
          Background box
        </Label>
        <Switch
          id="text-background"
          checked={item.style.background ?? false}
          disabled={readOnly}
          onCheckedChange={(background) => updateStyle({ background })}
        />
      </div>
    </div>
  )
}
