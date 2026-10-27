import type { DraftView } from '@/lib/ws'
import { Badge } from '@/components/ui/badge'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'

type Props = {
  name: string
  rating: number | null
  isBot: boolean
  view: DraftView | null
  typing: boolean
  submitted: boolean
  connected: boolean
}

// The opponent's prompt as it's being written: masked by the server (every character but whitespace is •), so
// you see its shape and length, never its words, until the match ends (plans/00 D10, plans/13 T5).
export function OpponentPanel({ name, rating, isBot, view, typing, submitted, connected }: Props) {
  return (
    <Card>
      <CardHeader>
        <CardTitle className="flex items-center gap-2 text-base">
          {name}
          {rating !== null && <span className="font-normal text-muted-foreground tabular-nums">{rating}</span>}
          <Badge variant="outline">{isBot ? 'bot' : 'human'}</Badge>
        </CardTitle>
      </CardHeader>
      <CardContent className="flex flex-col gap-3">
        <pre
          aria-label={`${name}'s prompt, hidden until the match ends`}
          className="min-h-56 overflow-hidden whitespace-pre-wrap break-all rounded-md border bg-muted/40 p-3 font-mono text-sm text-muted-foreground"
        >
          {view?.masked || (submitted ? '' : '…')}
        </pre>
        <div className="flex items-center justify-between text-sm text-muted-foreground">
          <span className="tabular-nums">{view ? `${view.chars} characters` : '0 characters'}</span>
          <span>
            {submitted ? (
              <Badge>submitted</Badge>
            ) : !connected ? (
              'live view paused'
            ) : typing ? (
              'typing…'
            ) : (
              'not submitted'
            )}
          </span>
        </div>
      </CardContent>
    </Card>
  )
}
