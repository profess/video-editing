/** Document types, generated from the backend's OpenAPI schema (Python is the source, G10). */
import type { components } from './schema'

type S = components['schemas']
export type ProjectDocument = S['ProjectDocument']
export type VideoTrack = S['VideoTrack']
export type AudioTrack = S['AudioTrack']
export type OverlayTrack = S['OverlayTrack']
export type VideoClip = S['VideoClip']
export type AudioClip = S['AudioClip']
export type TextItem = S['TextItem']
export type TextStyle = S['TextStyle']
export type Track = VideoTrack | AudioTrack | OverlayTrack
export type Clip = VideoClip | AudioClip

/** What the compositor needs to know about each asset: its intermediate's rate, frame count
 * and size, and what it contains (plans/07-a2 §2.4). */
export interface AssetFacts {
  rate_num: number
  rate_den: number
  frame_count: number
  width: number
  height: number
  has_video: boolean
  has_audio: boolean
}

export type Facts = Readonly<Record<string, AssetFacts>>

/** A document the compositor can't draw (e.g. a clip whose asset has no facts). */
export class CompositorError extends Error {}
