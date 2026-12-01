/**
 * The playback engine: two <video> elements, double-buffered.
 *
 * - The active element plays the current clip; the standby element is preloaded with the
 *   next clip and seeked to its in point, then the two swap at the boundary.
 * - While a clip plays, the clock follows the video's own currentTime (so buffering never
 *   desyncs picture and playhead); in gaps the clock follows wall time.
 * - While paused, every playhead change seeks the active element (scrubbing).
 * - A seek during playback (clicking the ruler) is picked up on the next frame.
 * - Each element caches by URL (`srcFor`: the proxy once ready, else the original); a newly
 *   ready proxy is picked up the next time a clip of that asset is loaded, never mid-clip.
 */
import { useEffect, useLayoutEffect, useRef, useState, type RefObject } from 'react'

import { useEditorStore } from '@/features/editor/model'
import { clipEnd, documentDuration, type ProjectDocument, type VideoClip } from '@/shared/api/types'

import { frameSlotAt, nextClip, slotAt } from './scheduler'

/** Re-seek tolerance while scrubbing (tight) and while playing (loose, avoids stutter). */
const SCRUB_TOLERANCE_S = 0.02
const PLAY_TOLERANCE_S = 0.25

export interface PlaybackState {
  /** Index (0/1) of the visible video element. */
  activeIndex: number
  /** Asset on screen, or null in a gap / empty project. */
  showing: string | null
  /** URLs the browser could not decode (an original before its proxy is ready). */
  unplayable: ReadonlySet<string>
}

function prepare(
  video: HTMLVideoElement,
  clip: VideoClip,
  sourceMs: number,
  tolerance: number,
  src: string,
): void {
  const isNewClip = video.dataset.clip !== clip.id
  if (video.dataset.src !== src || video.dataset.asset !== clip.asset_id) {
    video.dataset.asset = clip.asset_id
    video.dataset.src = src
    video.src = src
  }
  video.dataset.clip = clip.id
  const target = sourceMs / 1000
  if (!isNewClip && Math.abs(video.currentTime - target) <= tolerance) return
  if (video.readyState >= HTMLMediaElement.HAVE_METADATA) video.currentTime = target
  else video.addEventListener('loadedmetadata', () => (video.currentTime = target), { once: true })
}

export function usePlaybackEngine(
  doc: ProjectDocument | undefined,
  videos: readonly [RefObject<HTMLVideoElement | null>, RefObject<HTMLVideoElement | null>],
  srcFor: (assetId: string) => string,
): PlaybackState {
  const playing = useEditorStore((s) => s.playing)
  const playheadMs = useEditorStore((s) => s.playheadMs)
  const docRef = useRef(doc)
  const srcRef = useRef(srcFor)
  useLayoutEffect(() => {
    docRef.current = doc
    srcRef.current = srcFor
  })
  const active = useRef(0)
  const [state, setState] = useState<PlaybackState>({ activeIndex: 0, showing: null, unplayable: new Set() })

  const element = (index: number) => videos[index]?.current ?? null
  const show = (assetId: string | null) =>
    setState((prev) =>
      prev.showing === assetId && prev.activeIndex === active.current
        ? prev
        : { ...prev, showing: assetId, activeIndex: active.current },
    )

  // Decoding errors: mark the URL unplayable (e.g. an HEVC original before its proxy is ready).
  useEffect(() => {
    const onError = (event: Event) => {
      const src = (event.currentTarget as HTMLVideoElement).dataset.src
      if (!src) return
      setState((prev) =>
        prev.unplayable.has(src) ? prev : { ...prev, unplayable: new Set(prev.unplayable).add(src) },
      )
    }
    const elements = [element(0), element(1)].filter((e): e is HTMLVideoElement => e !== null)
    elements.forEach((e) => e.addEventListener('error', onError))
    return () => elements.forEach((e) => e.removeEventListener('error', onError))
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  /** Put `clip` on the active element at `sourceMs`, swapping in the standby when it holds it. */
  const activate = (clip: VideoClip, sourceMs: number, tolerance: number): HTMLVideoElement | null => {
    const standby = element(1 - active.current)
    if (element(active.current)?.dataset.clip !== clip.id && standby?.dataset.clip === clip.id) {
      element(active.current)?.pause()
      active.current = 1 - active.current
    }
    const video = element(active.current)
    if (!video) return null
    prepare(video, clip, sourceMs, tolerance, srcRef.current(clip.asset_id))
    video.muted = false
    const other = element(1 - active.current)
    if (other) other.muted = true
    show(clip.asset_id)
    return video
  }

  // Paused: show the frame under the playhead (scrubbing, edits, first load).
  useEffect(() => {
    if (playing || !doc) return
    const slot = frameSlotAt(doc, playheadMs, doc.settings.fps)
    if (slot.kind === 'gap') {
      show(null)
      return
    }
    activate(slot.clip, slot.sourceMs, SCRUB_TOLERANCE_S)?.pause()
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [playing, playheadMs, doc])

  // Playing: the clock follows the video inside clips and wall time in gaps.
  useEffect(() => {
    if (!playing) {
      element(0)?.pause()
      element(1)?.pause()
      return
    }
    const { setPlayhead, setPlaying } = useEditorStore.getState()
    let frame = 0
    let last = performance.now()
    let clock = useEditorStore.getState().playheadMs
    let published = clock

    const tick = (now: number) => {
      const current = docRef.current
      if (!current) return
      const wallDelta = now - last
      last = now
      const external = useEditorStore.getState().playheadMs
      if (Math.abs(external - published) > 1) clock = external // the user seeked

      const slot = slotAt(current, clock)
      if (slot.kind === 'gap') {
        show(null)
        element(0)?.pause()
        element(1)?.pause()
        clock += wallDelta
      } else {
        const { clip } = slot
        const video = activate(clip, slot.sourceMs, PLAY_TOLERANCE_S)
        if (video) {
          // A clip that runs to the end of its file leaves the video `ended` a few ms before
          // the clock reaches the boundary. Never call play() then: it restarts from 0.
          const finished = video.ended || video.currentTime * 1000 >= clip.source_out_ms
          if (finished) {
            clock = clipEnd(clip)
          } else {
            if (video.paused) void video.play().catch(() => undefined)
            if (video.readyState >= HTMLMediaElement.HAVE_CURRENT_DATA && !video.seeking) {
              clock = Math.max(clock, clip.timeline_start_ms + (video.currentTime * 1000 - clip.source_in_ms))
            }
          }
          const upcoming = nextClip(current, clip)
          const standby = element(1 - active.current)
          if (upcoming && standby && standby.dataset.clip !== upcoming.id) {
            prepare(
              standby,
              upcoming,
              upcoming.source_in_ms,
              SCRUB_TOLERANCE_S,
              srcRef.current(upcoming.asset_id),
            )
            standby.pause()
          }
          clock = Math.min(clock, clipEnd(clip))
        }
      }

      const end = documentDuration(current)
      if (clock >= end) {
        setPlayhead(end)
        setPlaying(false)
        return
      }
      published = Math.round(clock)
      setPlayhead(published)
      frame = requestAnimationFrame(tick)
    }

    frame = requestAnimationFrame(tick)
    return () => cancelAnimationFrame(frame)
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [playing])

  return state
}
