import { FilmIcon, MusicIcon, TypeIcon } from 'lucide-react'
import { useState } from 'react'

import { useEditorStore } from '@/features/editor/model'
import { op, type Operation, type Track } from '@/shared/api/types'
import {
  AlertDialog,
  AlertDialogAction,
  AlertDialogCancel,
  AlertDialogContent,
  AlertDialogDescription,
  AlertDialogFooter,
  AlertDialogHeader,
  AlertDialogTitle,
} from '@/shared/ui/alert-dialog'
import { Button } from '@/shared/ui/button'
import {
  DropdownMenu,
  DropdownMenuContent,
  DropdownMenuItem,
  DropdownMenuTrigger,
} from '@/shared/ui/dropdown-menu'

export function TrackMenu({ add, disabled }: { add: (kind: Track['kind']) => void; disabled: boolean }) {
  return (
    <DropdownMenu>
      <DropdownMenuTrigger asChild>
        <Button disabled={disabled} size="xs">
          + Track
        </Button>
      </DropdownMenuTrigger>
      <DropdownMenuContent>
        <DropdownMenuItem onSelect={() => add('video')}>Video</DropdownMenuItem>
        <DropdownMenuItem onSelect={() => add('audio')}>Audio</DropdownMenuItem>
        <DropdownMenuItem onSelect={() => add('overlay')}>Overlay</DropdownMenuItem>
      </DropdownMenuContent>
    </DropdownMenu>
  )
}

export function TrackHeader({
  track,
  main,
  proposed,
  canDelete,
  above,
  below,
  tracks,
  commit,
}: {
  track: Track
  main: boolean
  proposed: boolean
  canDelete: boolean
  above?: Track
  below?: Track
  tracks: Track[]
  commit: (operation: Operation) => void
}) {
  const KindIcon = track.kind === 'video' ? FilmIcon : track.kind === 'audio' ? MusicIcon : TypeIcon
  const solo = useEditorStore((state) => state.soloTrackIds.includes(track.id))
  const [confirm, setConfirm] = useState(false)
  const update = (
    params: Partial<Pick<Track, 'name' | 'locked' | 'sync_lock'>> & { hidden?: boolean; muted?: boolean },
  ) => commit(op('update_track', { track_id: track.id, ...params }))
  const move = (neighbor: Track) =>
    commit(op('move_track', { track_id: track.id, index: tracks.indexOf(neighbor) }))
  const occupied = (track.kind === 'overlay' ? track.items : track.clips).length > 0
  const remove = () => commit(op('delete_track', { track_id: track.id, force: occupied }))
  const toggle = (label: string, pressed: boolean, action: () => void, editable = true) => (
    <Button
      size="xs"
      variant={pressed ? 'secondary' : 'ghost'}
      aria-label={`${label} ${track.name}`}
      aria-pressed={pressed}
      disabled={editable && proposed}
      onClick={action}
    >
      {label}
    </Button>
  )

  return (
    <div className="min-w-0 flex-1">
      <div className="flex items-center gap-1">
        <KindIcon className="size-3 shrink-0" aria-label={`${track.kind} track`} />
        <input
          key={track.name}
          aria-label={`Name of ${track.name}`}
          defaultValue={track.name}
          maxLength={64}
          className="min-w-0 flex-1 rounded-sm bg-transparent px-1 text-foreground"
          readOnly={proposed}
          onBlur={(event) => {
            const name = event.currentTarget.value.trim()
            if (name && name !== track.name && !proposed) update({ name })
            else event.currentTarget.value = track.name
          }}
          onKeyDown={(event) => {
            if (event.key === 'Enter') event.currentTarget.blur()
            if (event.key === 'Escape') {
              event.currentTarget.value = track.name
              event.currentTarget.blur()
            }
          }}
        />
        {main && <span className="text-[9px]">Main</span>}
        <DropdownMenu>
          <DropdownMenuTrigger asChild>
            <Button size="icon-xs" variant="ghost" aria-label={`Manage ${track.name}`} disabled={proposed}>
              ⋯
            </Button>
          </DropdownMenuTrigger>
          <DropdownMenuContent>
            <DropdownMenuItem disabled={!above} onSelect={() => above && move(above)}>
              Move up
            </DropdownMenuItem>
            <DropdownMenuItem disabled={!below} onSelect={() => below && move(below)}>
              Move down
            </DropdownMenuItem>
            <DropdownMenuItem disabled={!canDelete} onSelect={() => (occupied ? setConfirm(true) : remove())}>
              Delete
            </DropdownMenuItem>
          </DropdownMenuContent>
        </DropdownMenu>
      </div>
      <div className="flex flex-wrap">
        {track.kind !== 'audio' && toggle('Hide', track.hidden, () => update({ hidden: !track.hidden }))}
        {track.kind !== 'overlay' && toggle('Mute', track.muted, () => update({ muted: !track.muted }))}
        {toggle('Solo', solo, () => useEditorStore.getState().toggleSolo(track.id), false)}
        {toggle('Lock', track.locked, () => update({ locked: !track.locked }))}
        {toggle('Sync', track.sync_lock, () => update({ sync_lock: !track.sync_lock }))}
      </div>
      <AlertDialog open={confirm} onOpenChange={setConfirm}>
        <AlertDialogContent>
          <AlertDialogHeader>
            <AlertDialogTitle>Delete {track.name}?</AlertDialogTitle>
            <AlertDialogDescription>
              This removes the track and its items. You can undo the edit.
            </AlertDialogDescription>
          </AlertDialogHeader>
          <AlertDialogFooter>
            <AlertDialogCancel>Cancel</AlertDialogCancel>
            <AlertDialogAction onClick={remove}>Delete track</AlertDialogAction>
          </AlertDialogFooter>
        </AlertDialogContent>
      </AlertDialog>
    </div>
  )
}
