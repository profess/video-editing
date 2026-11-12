/** Human-readable summaries of operations, for the agent panel and the history list. */
import { formatShort } from './time'

type Params = Record<string, unknown>

const num = (value: unknown): number | undefined => (typeof value === 'number' ? value : undefined)

function at(value: unknown): string {
  const ms = num(value)
  return ms === undefined ? '?' : formatShort(ms)
}

export function describeOperation(name: string, params: Params): string {
  switch (name) {
    case 'add_clip':
      return params.timeline_start_ms == null
        ? 'Added a clip at the end'
        : `Added a clip at ${at(params.timeline_start_ms)}`
    case 'delete_clip':
      return params.ripple ? 'Deleted a clip and closed the gap' : 'Deleted a clip'
    case 'move_clip':
      return params.insert
        ? `Moved a clip to ${at(params.timeline_start_ms)} (insert)`
        : `Moved a clip to ${at(params.timeline_start_ms)}`
    case 'trim_clip': {
      const parts = []
      if (params.source_in_ms != null) parts.push(`in ${at(params.source_in_ms)}`)
      if (params.source_out_ms != null) parts.push(`out ${at(params.source_out_ms)}`)
      return `Trimmed a clip (${parts.join(', ')})${params.ripple ? ', ripple' : ''}`
    }
    case 'split_clip':
      return `Split a clip at ${at(params.at_ms)}`
    case 'add_text':
      return `Added text "${String(params.text ?? '')}" at ${at(params.timeline_start_ms)}`
    case 'update_text':
      return params.text != null ? `Changed text to "${String(params.text)}"` : 'Changed a text item'
    case 'delete_text':
      return 'Deleted a text item'
    default:
      return name.replace(/_/g, ' ')
  }
}
