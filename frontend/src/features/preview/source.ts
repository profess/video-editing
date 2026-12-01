import { assetFileUrl, assetProxyUrl } from '@/shared/api/client'
import type { Asset } from '@/shared/api/types'

/** What the preview plays for an asset: its proxy once ready, else the original (plan 07-a3). */
export function previewSrc(asset: Asset | undefined, assetId: string): string {
  return asset?.media.proxy === 'ready' ? assetProxyUrl(assetId) : assetFileUrl(assetId)
}
