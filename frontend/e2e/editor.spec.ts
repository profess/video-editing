import { expect, test, type Page } from '@playwright/test'

import { FIXTURE } from './global-setup'

const clips = (page: Page) => page.getByRole('list', { name: 'Video track' }).getByRole('button')

async function createProject(page: Page, name: string) {
  await page.goto('/')
  await expect(page.getByText('connected')).toBeVisible()
  await page.getByRole('button', { name: 'New project' }).click()
  await page.getByLabel('Name').fill(name)
  await page.getByRole('button', { name: 'Create' }).click()
  await expect(page.getByRole('heading', { name })).toBeVisible()
}

/** Move the playhead by clicking the ruler at `seconds` (default zoom: 40 px per second). */
async function clickRuler(page: Page, seconds: number) {
  await page.getByLabel('Timeline ruler').click({ position: { x: seconds * 40, y: 10 } })
}

test.afterEach(async ({ page }) => {
  // Clean up the project this test created.
  const id = page.url().match(/projects\/([^/?]+)/)?.[1]
  if (id) await page.request.delete(`/api/projects/${id}`)
})

test('upload, edit on the timeline, undo, and export', async ({ page }) => {
  await createProject(page, `e2e ${Date.now()}`)

  await page.getByLabel('Upload video files').setInputFiles(FIXTURE)
  const asset = page.getByLabel('Asset clip.mp4')
  await expect(asset).toBeVisible()
  await asset.hover()
  await page.getByRole('button', { name: 'Add clip.mp4 to the timeline' }).click()
  await expect(clips(page)).toHaveCount(1)
  await expect(clips(page).first()).toHaveAccessibleName(/0:00 to 0:06/)

  // Split at 2 s, then ripple-delete the selected right half.
  await clickRuler(page, 2)
  await page.keyboard.press('s')
  await expect(clips(page)).toHaveCount(2)
  await page.keyboard.press('Shift+Delete')
  await expect(clips(page)).toHaveCount(1)
  await expect(clips(page).first()).toHaveAccessibleName(/0:00 to 0:02/)

  // Undo restores the deleted half.
  await page.getByRole('button', { name: 'Undo', exact: true }).click()
  await expect(clips(page)).toHaveCount(2)

  // Add a title and export.
  await clickRuler(page, 0)
  await page.keyboard.press('t')
  await expect(page.getByRole('button', { name: /Text “Title”/ })).toBeVisible()

  await page.getByRole('button', { name: 'Export' }).click()
  await page.getByRole('button', { name: 'Start export' }).click()
  const download = page.getByRole('link', { name: 'Download MP4' })
  await expect(download).toBeVisible({ timeout: 90_000 })
  const response = await page.request.get((await download.getAttribute('href'))!)
  expect(response.status()).toBe(200)
  expect(response.headers()['content-type']).toBe('video/mp4')
  expect((await response.body()).byteLength).toBeGreaterThan(10_000)
})

test('the agent edits the project and can be undone in one click', async ({ page }) => {
  test.skip(!process.env.E2E_AGENT, 'needs the real model: set E2E_AGENT=1 (and NRP_API_KEY on the backend)')
  await createProject(page, `e2e agent ${Date.now()}`)
  await page.getByLabel('Upload video files').setInputFiles(FIXTURE)
  await page.getByLabel('Asset clip.mp4').hover()
  await page.getByRole('button', { name: 'Add clip.mp4 to the timeline' }).click()
  await expect(clips(page)).toHaveCount(1)

  await page.getByRole('tab', { name: 'Agent' }).click()
  await page.getByLabel('Agent request').fill('Trim the first 2 seconds off the video')
  await page.getByRole('button', { name: 'Send' }).click()
  await expect(page.getByRole('button', { name: 'Undo agent edit' })).toBeVisible({ timeout: 90_000 })
  await expect(clips(page).first()).toHaveAccessibleName(/0:00 to 0:04/)

  await page.getByRole('button', { name: 'Undo agent edit' }).click()
  await expect(clips(page).first()).toHaveAccessibleName(/0:00 to 0:06/)
})
