import { useState } from 'react'
import type { RatingPoint } from '@/api/client'

const W = 640
const H = 180
const PAD = { top: 12, right: 12, bottom: 22, left: 40 }

// Rating after each rated match (plans/09). One series, so no legend: the card title names it. Hovering snaps
// to the nearest match; the same data is in a visually hidden table for screen readers.
export function RatingChart({ points, start }: { points: RatingPoint[]; start: number }) {
  const [hover, setHover] = useState<number | null>(null)
  const series = [{ match_id: 0, rating: start, at: '' }, ...points]
  const ratings = series.map((p) => p.rating)
  const lo = Math.min(...ratings) - 10
  const hi = Math.max(...ratings) + 10
  const x = (i: number) => PAD.left + (i / Math.max(1, series.length - 1)) * (W - PAD.left - PAD.right)
  const y = (r: number) => PAD.top + ((hi - r) / (hi - lo)) * (H - PAD.top - PAD.bottom)
  const path = series.map((p, i) => `${i ? 'L' : 'M'}${x(i).toFixed(1)},${y(p.rating).toFixed(1)}`).join(' ')
  const active = hover === null ? null : series[hover]

  return (
    <figure className="flex flex-col gap-2">
      <svg
        viewBox={`0 0 ${W} ${H}`}
        className="h-auto w-full touch-none"
        role="img"
        aria-label={`Rating from ${start} to ${ratings[ratings.length - 1]} over ${points.length} rated matches`}
        onPointerMove={(e) => {
          const box = e.currentTarget.getBoundingClientRect()
          const px = ((e.clientX - box.left) / box.width) * W
          const i = Math.round(((px - PAD.left) / (W - PAD.left - PAD.right)) * (series.length - 1))
          setHover(Math.min(series.length - 1, Math.max(0, i)))
        }}
        onPointerLeave={() => setHover(null)}
      >
        {[hi - 10, lo + 10].map((r) => (
          <g key={r}>
            <line x1={PAD.left} x2={W - PAD.right} y1={y(r)} y2={y(r)} className="stroke-border" strokeWidth={1} />
            <text x={PAD.left - 6} y={y(r) + 4} textAnchor="end" className="fill-muted-foreground text-[11px] tabular-nums">
              {r}
            </text>
          </g>
        ))}
        <path d={path} fill="none" className="stroke-primary" strokeWidth={2} strokeLinejoin="round" />
        {series.map((p, i) => (
          <circle key={i} cx={x(i)} cy={y(p.rating)} r={i === hover ? 5 : 4} className="fill-primary stroke-background" strokeWidth={2} />
        ))}
        {active && hover !== null && (
          <line x1={x(hover)} x2={x(hover)} y1={PAD.top} y2={H - PAD.bottom} className="stroke-muted-foreground" strokeDasharray="3 3" />
        )}
        <text x={PAD.left} y={H - 6} className="fill-muted-foreground text-[11px]">
          start
        </text>
        <text x={W - PAD.right} y={H - 6} textAnchor="end" className="fill-muted-foreground text-[11px]">
          latest
        </text>
      </svg>
      <figcaption className="h-5 text-sm text-muted-foreground tabular-nums" aria-live="polite">
        {active ? (hover === 0 ? `Start: ${active.rating}` : `After match #${active.match_id}: ${active.rating}`) : 'Hover to see each match'}
      </figcaption>
      <table className="sr-only">
        <caption>Rating after each rated match</caption>
        <thead>
          <tr>
            <th>Match</th>
            <th>Rating</th>
          </tr>
        </thead>
        <tbody>
          {points.map((p) => (
            <tr key={p.match_id}>
              <td>{p.match_id}</td>
              <td>{p.rating}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </figure>
  )
}
