/**
 * The whole demo sequence (plan 11 §4.3, S1–S7) in the browser, with the real model. Content
 * correctness of the agent steps is the demo-chain eval's job (`eval_footage.py --demo`); this
 * checks that the UI flow works end to end. The prompts are exactly the ones in DEMO.md.
 */
import { existsSync, rmSync, writeFileSync } from 'node:fs'
import path from 'node:path'

import { expect, test, type Page } from '@playwright/test'

import { FIXTURE_DIRECTORY, inBackend } from './global-setup'

const EVAL_DIRECTORY = path.resolve(FIXTURE_DIRECTORY, '../eval')
const TALK = path.join(EVAL_DIRECTORY, 'talk.mp4')
const BROLL = path.join(EVAL_DIRECTORY, 'broll.mp4')
const EXPORT_FILE = 'demo-export.mp4'

const CLEANUP = 'Cut all the silences and the ums and uhs'
const BROLL_PROMPT =
  'Put the B-roll over the part where I say the second trick is to start with your best line'
const TITLE = "Add a title 'Three editing tricks' for the first 3 seconds"

const MINUTE = 60_000
const INDEXING = 30 * MINUTE
const AGENT_STEP = 5 * MINUTE
const EXPORT = 10 * MINUTE
const FRAME_MS = 1000 / 60

const mainRow = (page: Page) => page.getByRole('list', { name: 'Video track' })
const brollClips = (page: Page) => page.getByRole('button', { name: /^Clip broll\.mp4,/ })

/** The timeline duration in ms, from the transport's "current / total" text. */
async function totalMs(page: Page): Promise<number> {
  const text = await page.getByText(/^\d+:\d{2}\.\d{3} \/ \d+:\d{2}\.\d{3}$/).textContent()
  const [, minutes, seconds, millis] = text!.split(' / ')[1].match(/^(\d+):(\d{2})\.(\d{3})$/)!
  return Number(minutes) * 60_000 + Number(seconds) * 1000 + Number(millis)
}

async function agentRequest(page: Page, mode: 'Plan' | 'Normal', prompt: string) {
  await page.getByRole('radio', { name: mode }).click()
  await page.getByLabel('Agent request').fill(prompt)
  await page.getByRole('button', { name: mode === 'Plan' ? 'Propose' : 'Send' }).click()
}

test.afterEach(async ({ page }) => {
  rmSync(path.join(FIXTURE_DIRECTORY, EXPORT_FILE), { force: true })
  const id = page.url().match(/projects\/([^/?]+)/)?.[1]
  if (id) await page.request.delete(`/api/projects/${id}`)
})

test('the demo sequence: cleanup, undo/redo, B-roll, title, manual trim, export (plan 11)', async ({
  page,
}) => {
  test.skip(!process.env.E2E_AGENT, 'needs the real model: set E2E_AGENT=1 (and NRP_API_KEY on the backend)')
  test.skip(
    !existsSync(TALK) || !existsSync(BROLL),
    'needs data/eval/talk.mp4 and broll.mp4: run the two-step fixture generation in backend/scripts/AGENTS.md',
  )
  test.setTimeout(60 * MINUTE)

  // S1: a project with both files uploaded, indexed and prepared, and the talk on the main track.
  await page.goto('/')
  await expect(page.getByText('connected')).toBeVisible()
  await page.getByRole('button', { name: 'New project' }).click()
  const name = `e2e demo ${Date.now()}`
  await page.getByLabel('Name').fill(name)
  await page.getByRole('button', { name: 'Create' }).click()
  await expect(page.getByRole('heading', { name })).toBeVisible()
  const projectId = page.url().split('/').at(-1)

  await page.getByLabel('Upload video files').setInputFiles([TALK, BROLL])
  for (const file of ['talk.mp4', 'broll.mp4']) {
    await expect(page.getByLabel(`Asset ${file}`).getByText('Indexed')).toBeVisible({ timeout: INDEXING })
  }
  await expect
    .poll(
      async () => {
        const response = await page.request.get(`/api/projects/${projectId}/assets`)
        const assets = (await response.json()) as { media: Record<string, string> }[]
        return (
          assets.length === 2 &&
          assets.every((a) => a.media.proxy === 'ready' && a.media.intermediate === 'ready')
        )
      },
      { timeout: INDEXING, intervals: [2_000] },
    )
    .toBe(true)

  await page.getByLabel('Asset talk.mp4').hover()
  await page.getByRole('button', { name: 'Add talk.mp4 to the timeline' }).click()
  await expect(mainRow(page).getByRole('button')).toHaveCount(1)
  const t0 = await totalMs(page)
  expect(t0).toBeGreaterThan(0)

  // S2: Plan mode cleanup, reviewed in Proposed and Current, then applied.
  await page.getByRole('tab', { name: 'Agent' }).click()
  await agentRequest(page, 'Plan', CLEANUP)
  const card = page.getByRole('region', { name: 'Proposal review' })
  await expect(card).toBeVisible({ timeout: AGENT_STEP })
  await expect(card.getByRole('list', { name: 'Changes' }).getByRole('listitem').first()).toBeVisible()
  await card.getByRole('radio', { name: 'Proposed' }).click()
  await expect.poll(() => totalMs(page)).toBeLessThan(t0)
  await card.getByRole('radio', { name: 'Current' }).click()
  await expect.poll(() => totalMs(page)).toBe(t0)
  await card.getByRole('button', { name: 'Apply' }).click()
  await expect(card).toBeHidden()
  await expect.poll(() => totalMs(page)).toBeLessThan(t0)
  const t1 = await totalMs(page)

  // S3: one click undoes the whole cleanup; the header Redo brings it back.
  await page.getByRole('button', { name: 'Undo agent edit' }).click()
  await expect.poll(() => totalMs(page)).toBe(t0)
  await page.getByRole('button', { name: 'Redo', exact: true }).click()
  await expect.poll(() => totalMs(page)).toBe(t1)

  // S4: Normal mode, the B-roll goes on a video row above the main row.
  await agentRequest(page, 'Normal', BROLL_PROMPT)
  await expect(brollClips(page)).toHaveCount(1, { timeout: AGENT_STEP })
  const brollRow = page.getByRole('list').filter({ has: brollClips(page) })
  await expect(brollRow).not.toHaveAccessibleName('Video track')
  const rowBox = (await brollRow.boundingBox())!
  const mainBox = (await mainRow(page).boundingBox())!
  expect(rowBox.y).toBeLessThan(mainBox.y)

  // S5: a title at the start of the overlay row.
  await agentRequest(page, 'Normal', TITLE)
  await expect(page.getByRole('button', { name: /^Text “.*three editing tricks.*”, 0:00 to /i })).toBeVisible(
    {
      timeout: AGENT_STEP,
    },
  )

  // S6: Shift-drag (ripple) the right edge of the last main-track clip longer than 1.5 s left by
  // about 1 s (40 px per second). The cleanup can leave a sliver of a few ms as the last clip
  // (the trailing silence ends just before the file), which cannot be trimmed by a second.
  const before = await totalMs(page)
  const mainClips = mainRow(page).getByRole('button')
  let target = mainClips.last()
  for (let i = (await mainClips.count()) - 1; i >= 0; i--) {
    target = mainClips.nth(i)
    if ((await target.boundingBox())!.width > 60) break
  }
  const trimEnd = target.getByTestId('trim-end')
  await trimEnd.scrollIntoViewIfNeeded()
  await target.hover()
  const handle = (await trimEnd.boundingBox())!
  const [x, y] = [handle.x + handle.width / 2, handle.y + handle.height / 2]
  await page.mouse.move(x, y)
  await page.keyboard.down('Shift')
  await page.mouse.down()
  await page.mouse.move(x - 40, y, { steps: 8 })
  await page.mouse.up()
  await page.keyboard.up('Shift')
  await expect.poll(() => totalMs(page)).toBeLessThan(before)
  const timeline = await totalMs(page)

  // S7: export; the MP4's video stream lasts as long as the timeline, within one frame.
  await page.getByRole('button', { name: 'Export' }).click()
  await page.getByRole('button', { name: 'Start export' }).click()
  const download = page.getByRole('link', { name: 'Download MP4' })
  await expect(download).toBeVisible({ timeout: EXPORT })
  const response = await page.request.get((await download.getAttribute('href'))!)
  expect(response.status()).toBe(200)
  writeFileSync(path.join(FIXTURE_DIRECTORY, EXPORT_FILE), await response.body())
  const probe = JSON.parse(
    inBackend(
      [
        'ffprobe',
        '-v',
        'error',
        '-show_entries',
        'stream=codec_type,duration',
        '-of',
        'json',
        `/data/e2e/${EXPORT_FILE}`,
      ],
      true,
    ).toString(),
  ) as { streams: { codec_type: string; duration: string }[] }
  const video = probe.streams.filter((s) => s.codec_type === 'video')
  expect(video).toHaveLength(1)
  expect(probe.streams.filter((s) => s.codec_type === 'audio')).toHaveLength(1)
  expect(Math.abs(Number(video[0].duration) * 1000 - timeline)).toBeLessThanOrEqual(FRAME_MS)
})
