/** Human-readable summaries of operations, for the agent panel and the history list. */
import { formatShort } from './time'

type Params = Record<string, unknown>

const num = (value: unknown): number | undefined => (typeof value === 'number' ? value : undefined)

function at(value: unknown): string {
  const ms = num(value)
  return ms === undefined ? '?' : formatShort(ms)
}

function newTrackSuffix(params: Params): string {
  const track = params.new_track
  if (!track || typeof track !== 'object' || !('kind' in track)) return ''
  return track.kind === 'audio' || track.kind === 'video' ? ` on a new ${track.kind} track` : ''
}

export function describeOperation(name: string, params: Params): string {
  switch (name) {
    case 'add_track':
      return `Added a ${String(params.kind ?? '')} track`
    case 'update_track':
      return params.name ? `Renamed a track to ${String(params.name)}` : 'Changed track settings'
    case 'move_track':
      return 'Reordered a track'
    case 'delete_track':
      return 'Deleted a track'
    case 'add_clip':
      return params.timeline_start_ms == null
        ? `Added a clip at the end${newTrackSuffix(params)}`
        : `Added a clip at ${at(params.timeline_start_ms)}${newTrackSuffix(params)}`
    case 'delete_clip':
      return params.ripple ? 'Deleted a clip and closed the gap' : 'Deleted a clip'
    case 'move_clip':
      return params.insert
        ? `Moved a clip to ${at(params.timeline_start_ms)} (insert)`
        : `Moved a clip to ${at(params.timeline_start_ms)}${newTrackSuffix(params)}`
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
