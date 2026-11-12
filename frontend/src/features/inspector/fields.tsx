/** Inspector inputs that commit once (blur / Enter), so each change is one undo step. */
import { useState } from 'react'

import { formatTime, parseTime, snapToFrame, type Ms } from '@/shared/lib/time'
import { cn } from '@/shared/lib/utils'
import { Input } from '@/shared/ui/input'
import { Label } from '@/shared/ui/label'

export function TimeField({
  id,
  label,
  value,
  fps,
  onCommit,
  disabled,
}: {
  id: string
  label: string
  value: Ms
  fps: number
  onCommit: (ms: Ms) => void
  disabled?: boolean
}) {
  const [text, setText] = useState(formatTime(value))
  const [invalid, setInvalid] = useState(false)
  // When the committed value changes (an edit, undo, or another client), show it.
  const [shownValue, setShownValue] = useState(value)
  if (shownValue !== value) {
    setShownValue(value)
    setText(formatTime(value))
    setInvalid(false)
  }

  const commit = () => {
    const parsed = parseTime(text)
    if (parsed === null) {
      setInvalid(true)
      return
    }
    const snapped = snapToFrame(parsed, fps)
    setText(formatTime(snapped))
    setInvalid(false)
    if (snapped !== value) onCommit(snapped)
  }

  return (
    <div className="grid gap-1.5">
      <Label htmlFor={id} className="text-xs text-muted-foreground">
        {label}
      </Label>
      <Input
        id={id}
        value={text}
        disabled={disabled}
        aria-invalid={invalid}
        className={cn('h-8 font-mono text-xs tabular-nums', invalid && 'border-destructive')}
        onChange={(event) => setText(event.target.value)}
        onBlur={commit}
        onKeyDown={(event) => {
          if (event.key === 'Enter') event.currentTarget.blur()
          if (event.key === 'Escape') {
            setText(formatTime(value))
            event.currentTarget.blur()
          }
        }}
      />
    </div>
  )
}

export function ReadOnlyField({ label, value }: { label: string; value: string }) {
  return (
    <div className="grid gap-1">
      <span className="text-xs text-muted-foreground">{label}</span>
      <span className="truncate text-sm">{value}</span>
    </div>
  )
}
