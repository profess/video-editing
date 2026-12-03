import type { Layer, VideoLayer } from './scene'
import { drawText } from './text'

/** Gives the picture for a video layer. Implementations keep one decoder per clipId (never per
 * asset: two clips of one asset out of order would need backward seeks). */
export interface FrameSource {
  frame(layer: VideoLayer): Promise<CanvasImageSource>
}

type Ctx2D = CanvasRenderingContext2D | OffscreenCanvasRenderingContext2D

/** Draw one output frame: black, then every layer bottom to top. Upper tracks' letterbox bars
 * stay transparent (only the picture is drawn), so the track below shows through. */
export async function draw(layers: Layer[], frames: FrameSource, ctx: Ctx2D, W: number, H: number): Promise<void> {
  ctx.globalAlpha = 1
  ctx.fillStyle = 'black'
  ctx.fillRect(0, 0, W, H)
  for (const layer of layers) {
    if (layer.kind === 'video') {
      const image = await frames.frame(layer)
      ctx.drawImage(image, layer.rect.x, layer.rect.y, layer.rect.width, layer.rect.height)
    } else {
      drawText(ctx, layer.text, layer.style, W, H)
    }
  }
}
