import { KeyboardIcon } from 'lucide-react'

import { Button } from '@/shared/ui/button'
import { Dialog, DialogContent, DialogHeader, DialogTitle, DialogTrigger } from '@/shared/ui/dialog'
import { Kbd } from '@/shared/ui/kbd'

const SHORTCUTS: [string, string][] = [
  ['Space', 'Play / pause'],
  ['← / →', 'Previous / next frame'],
  ['Home / End', 'Go to start / end'],
  ['S', 'Split at playhead'],
  ['T', 'Add text at playhead'],
  ['Delete', 'Delete selection'],
  ['⇧ Delete', 'Ripple delete clip'],
  ['⌘ Z / ⇧⌘ Z', 'Undo / redo'],
  ['Esc', 'Clear selection'],
  ['⌘ + scroll', 'Zoom timeline'],
  ['Alt + drag', 'Insert-move (reorder) a clip'],
  ['Shift + trim', 'Ripple trim'],
  ['⇧ Tab', 'Switch agent mode (Normal / Plan), in the agent request box'],
  ['?', 'Show shortcuts'],
]

export function ShortcutsDialog({
  open,
  onOpenChange,
}: {
  open: boolean
  onOpenChange: (open: boolean) => void
}) {
  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogTrigger asChild>
        <Button variant="ghost" size="icon-sm" aria-label="Keyboard shortcuts">
          <KeyboardIcon />
        </Button>
      </DialogTrigger>
      <DialogContent>
        <DialogHeader>
          <DialogTitle>Keyboard shortcuts</DialogTitle>
        </DialogHeader>
        <dl className="grid grid-cols-[auto_1fr] gap-x-6 gap-y-2 text-sm">
          {SHORTCUTS.map(([keys, action]) => (
            <div key={keys} className="contents">
              <dt>
                <Kbd>{keys}</Kbd>
              </dt>
              <dd className="text-muted-foreground">{action}</dd>
            </div>
          ))}
        </dl>
      </DialogContent>
    </Dialog>
  )
}
