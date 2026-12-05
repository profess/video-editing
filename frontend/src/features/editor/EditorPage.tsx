import { ArrowLeftIcon, Redo2Icon, Undo2Icon } from 'lucide-react'
import { useEffect, useState } from 'react'
import { Link, useParams } from 'react-router'

import { AgentPanel } from '@/features/agent'
import { ExportDialog } from '@/features/export'
import { HistoryPopover, useHistory } from '@/features/history'
import { Inspector } from '@/features/inspector'
import { LibraryPanel } from '@/features/library'
import { Preview } from '@/features/preview'
import { Timeline, useTimelineActions } from '@/features/timeline'
import { documentDuration } from '@/shared/api/types'
import { useHotkeys } from '@/shared/hooks/useHotkeys'
import { frameAt, frameTime } from '@/shared/lib/time'
import { Badge } from '@/shared/ui/badge'
import { Button } from '@/shared/ui/button'
import { ResizableHandle, ResizablePanel, ResizablePanelGroup } from '@/shared/ui/resizable'
import { Skeleton } from '@/shared/ui/skeleton'
import { Tabs, TabsContent, TabsList, TabsTrigger } from '@/shared/ui/tabs'
import { Tooltip, TooltipContent, TooltipTrigger } from '@/shared/ui/tooltip'

import {
  useDisplayedDocument,
  useDisplayedSourceSync,
  useEditorStore,
  useIsProposedView,
  useProject,
  useUndoRedo,
} from './model'
import { ShortcutsDialog } from './ShortcutsDialog'

export function EditorPage() {
  const { projectId = '' } = useParams()
  // Keyed by project: opening another project remounts the editor with fresh UI state.
  return <Editor key={projectId} projectId={projectId} />
}

function Editor({ projectId }: { projectId: string }) {
  const project = useProject(projectId)
  useDisplayedSourceSync(projectId)

  useEffect(() => {
    useEditorStore.getState().reset()
  }, [])

  if (project.isPending) {
    return (
      <div className="grid h-full grid-rows-[3rem_1fr_16rem] gap-2 p-2">
        <Skeleton />
        <Skeleton />
        <Skeleton />
      </div>
    )
  }
  if (project.isError) throw project.error

  return (
    <div className="flex h-full flex-col">
      <TopBar projectId={projectId} name={project.data.name} version={project.data.version} />
      <EditorShortcuts projectId={projectId} />
      <ResizablePanelGroup orientation="vertical" className="min-h-0 flex-1">
        <ResizablePanel defaultSize="62%" minSize="30%">
          <ResizablePanelGroup orientation="horizontal">
            <ResizablePanel defaultSize="20%" minSize="12%" className="border-r">
              <LibraryPanel projectId={projectId} />
            </ResizablePanel>
            <ResizableHandle />
            <ResizablePanel defaultSize="55%" minSize="30%">
              <Preview projectId={projectId} />
            </ResizablePanel>
            <ResizableHandle />
            <ResizablePanel defaultSize="25%" minSize="18%" className="border-l">
              <SidePanels projectId={projectId} />
            </ResizablePanel>
          </ResizablePanelGroup>
        </ResizablePanel>
        <ResizableHandle />
        <ResizablePanel defaultSize="38%" minSize="18%">
          <Timeline projectId={projectId} />
        </ResizablePanel>
      </ResizablePanelGroup>
    </div>
  )
}

function SidePanels({ projectId }: { projectId: string }) {
  return (
    <Tabs defaultValue="inspector" className="flex h-full flex-col gap-0">
      <TabsList className="m-2 grid w-auto grid-cols-2">
        <TabsTrigger value="inspector">Inspector</TabsTrigger>
        <TabsTrigger value="agent">Agent</TabsTrigger>
      </TabsList>
      <TabsContent value="inspector" className="min-h-0 flex-1 overflow-auto">
        <Inspector projectId={projectId} />
      </TabsContent>
      {/* Force-mounted so the conversation and job polling survive tab switches. */}
      <TabsContent value="agent" forceMount className="min-h-0 flex-1 data-[state=inactive]:hidden">
        <AgentPanel projectId={projectId} />
      </TabsContent>
    </Tabs>
  )
}

function TopBar({ projectId, name, version }: { projectId: string; name: string; version: number }) {
  const { undo, redo, isPending } = useUndoRedo(projectId)
  const proposed = useIsProposedView() // view-only while a proposal is shown (plan 09)
  const history = useHistory(projectId).data ?? []
  const canUndo = history.some((entry) => entry.applied)
  const canRedo = history.some((entry) => !entry.applied)
  const [shortcutsOpen, setShortcutsOpen] = useState(false)
  useHotkeys({ '?': () => setShortcutsOpen(true), 'shift+?': () => setShortcutsOpen(true) })

  return (
    <header className="flex h-12 shrink-0 items-center gap-2 border-b px-3">
      <Button asChild variant="ghost" size="icon-sm" aria-label="Back to projects">
        <Link to="/">
          <ArrowLeftIcon />
        </Link>
      </Button>
      <h1 className="truncate text-sm font-semibold">{name}</h1>
      <Badge variant="secondary" className="font-mono text-[10px]">
        v{version}
      </Badge>
      <div className="ml-auto flex items-center gap-1">
        <Tooltip>
          <TooltipTrigger asChild>
            <Button
              variant="ghost"
              size="icon-sm"
              aria-label="Undo"
              disabled={!canUndo || isPending || proposed}
              onClick={undo}
            >
              <Undo2Icon />
            </Button>
          </TooltipTrigger>
          <TooltipContent>Undo (⌘Z)</TooltipContent>
        </Tooltip>
        <Tooltip>
          <TooltipTrigger asChild>
            <Button
              variant="ghost"
              size="icon-sm"
              aria-label="Redo"
              disabled={!canRedo || isPending || proposed}
              onClick={redo}
            >
              <Redo2Icon />
            </Button>
          </TooltipTrigger>
          <TooltipContent>Redo (⇧⌘Z)</TooltipContent>
        </Tooltip>
        <HistoryPopover projectId={projectId} />
        <ShortcutsDialog open={shortcutsOpen} onOpenChange={setShortcutsOpen} />
        <ExportDialog projectId={projectId} />
      </div>
    </header>
  )
}

/** Global editor shortcuts (exported for tests). */
export function EditorShortcuts({ projectId }: { projectId: string }) {
  // Playback shortcuts follow the displayed document (the proposal in Proposed view).
  const doc = useDisplayedDocument(projectId)
  const { undo, redo } = useUndoRedo(projectId)
  const timeline = useTimelineActions(projectId)

  const stepFrames = (frames: number) => {
    if (!doc) return
    const { playheadMs, setPlayhead, setPlaying } = useEditorStore.getState()
    const fps = doc.settings.fps
    setPlaying(false)
    setPlayhead(
      Math.min(documentDuration(doc), Math.max(0, frameTime(frameAt(playheadMs, fps) + frames, fps))),
    )
  }

  useHotkeys({
    ' ': () => {
      const { playing, setPlaying, playheadMs, setPlayhead } = useEditorStore.getState()
      const duration = doc ? documentDuration(doc) : 0
      if (duration === 0) return
      if (!playing && playheadMs >= duration) setPlayhead(0)
      setPlaying(!playing)
    },
    ArrowLeft: () => stepFrames(-1),
    ArrowRight: () => stepFrames(1),
    Home: () => useEditorStore.getState().setPlayhead(0),
    End: () => doc && useEditorStore.getState().setPlayhead(documentDuration(doc)),
    s: () => void timeline.split(),
    t: () => void timeline.addText(),
    Delete: () => void timeline.deleteSelection(false),
    Backspace: () => void timeline.deleteSelection(false),
    'shift+Delete': () => void timeline.deleteSelection(true),
    'shift+Backspace': () => void timeline.deleteSelection(true),
    'mod+z': undo,
    'shift+mod+z': redo,
    Escape: () => useEditorStore.getState().select(null),
  })
  return null
}
