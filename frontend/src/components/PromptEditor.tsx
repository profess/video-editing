import { MAX_PROMPT_CHARS } from '@/api/client'
import { Button } from '@/components/ui/button'
import { Label } from '@/components/ui/label'
import { Textarea } from '@/components/ui/textarea'
import { cn } from '@/lib/utils'

type Props = {
  value: string
  onChange: (value: string) => void
  onSubmit: () => void
  submitting: boolean
}

export function PromptEditor({ value, onChange, onSubmit, submitting }: Props) {
  const length = value.length
  const tooLong = length > MAX_PROMPT_CHARS
  const canSubmit = value.trim().length > 0 && !tooLong && !submitting

  return (
    <div className="flex flex-col gap-2">
      <Label htmlFor="prompt">Your prompt</Label>
      <Textarea
        id="prompt"
        value={value}
        onChange={(e) => onChange(e.target.value)}
        onKeyDown={(e) => {
          if ((e.metaKey || e.ctrlKey) && e.key === 'Enter' && canSubmit) onSubmit()
        }}
        placeholder="Write the system prompt the model will receive. Each test input is sent as the user message."
        className="min-h-56 font-mono text-sm"
        aria-invalid={tooLong}
      />
      <div className="flex items-center justify-between gap-3">
        <span className={cn('text-sm tabular-nums', tooLong ? 'text-destructive' : 'text-muted-foreground')}>
          {length} / {MAX_PROMPT_CHARS} characters
        </span>
        <Button onClick={onSubmit} disabled={!canSubmit}>
          {submitting ? 'Submitting…' : 'Submit prompt'}
        </Button>
      </div>
    </div>
  )
}
