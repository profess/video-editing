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

  const projectId = page.url().split('/').at(-1)
  await expect
    .poll(
      async () => {
        const response = await page.request.get(`/api/projects/${projectId}/assets`)
        const assets = (await response.json()) as { media: { intermediate?: string } }[]
        return assets[0]?.media.intermediate
      },
      { timeout: 25_000 },
    )
    .toBe('ready')
  await page.getByRole('button', { name: 'Export' }).click()
  await page.getByRole('button', { name: 'Start export' }).click()
  const download = page.getByRole('link', { name: 'Download MP4' })
  await expect(download).toBeVisible({ timeout: 90_000 })
  const response = await page.request.get((await download.getAttribute('href'))!)
  expect(response.status()).toBe(200)
  expect(response.headers()['content-type']).toBe('video/mp4')
  expect((await response.body()).byteLength).toBeGreaterThan(10_000)
})

test('dropping a library clip onto a clip makes room instead of failing', async ({ page }) => {
  await createProject(page, `e2e make room ${Date.now()}`)
  await page.getByLabel('Upload video files').setInputFiles(FIXTURE)
  const asset = page.getByLabel('Asset clip.mp4')
  await asset.hover()
  const add = page.getByRole('button', { name: 'Add clip.mp4 to the timeline' })
  await add.click()
  await expect(clips(page)).toHaveCount(1)
  await asset.hover()
  await add.click()
  await expect(clips(page)).toHaveCount(2) // 0:00-0:06 and 0:06-0:12

  // Drop at 1 s, inside the first clip: it goes in at that clip's start and the rest move right.
  const track = page.getByRole('list', { name: 'Video track' })
  await asset.dragTo(track, { targetPosition: { x: 40, y: 32 } }) // 40 px per second
  await expect(clips(page)).toHaveCount(3)
  await expect(clips(page).nth(0)).toHaveAccessibleName(/0:00 to 0:06/)
  await expect(clips(page).nth(0)).toHaveAttribute('aria-pressed', 'true') // the new clip is selected
  await expect(clips(page).nth(2)).toHaveAccessibleName(/0:12 to 0:18/)

  // One drop is one undo step.
  await page.getByRole('button', { name: 'Undo', exact: true }).click()
  await expect(clips(page)).toHaveCount(2)
})

test('dragging the playhead head scrubs the preview', async ({ page }) => {
  await createProject(page, `e2e scrub ${Date.now()}`)
  await page.getByLabel('Upload video files').setInputFiles(FIXTURE)
  await page.getByLabel('Asset clip.mp4').hover()
  await page.getByRole('button', { name: 'Add clip.mp4 to the timeline' }).click()
  await expect(clips(page)).toHaveCount(1)

  const head = page.getByRole('slider', { name: 'Playhead' })
  const box = (await head.boundingBox())!
  const [x, y] = [box.x + box.width / 2, box.y + box.height / 2]
  await page.mouse.move(x, y)
  await page.mouse.down()
  await page.mouse.move(x + 60, y, { steps: 5 }) // 40 px per second: 1.5 s, mid-drag
  await expect(head).toHaveAttribute('aria-valuenow', /^1[45]\d\d$/) // follows during the drag
  await page.mouse.move(x + 120, y, { steps: 5 }) // 3 s
  await page.mouse.up()

  const now = Number(await head.getAttribute('aria-valuenow'))
  expect(now).toBeGreaterThanOrEqual(2900)
  expect(now).toBeLessThanOrEqual(3100)
  await expect(page.getByText(/^0:0(2\.9|3\.0)\d\d \/ 0:06\.000$/)).toBeVisible()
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

test('Plan mode proposes a cut, plays it before Apply, then applies and undoes it (plan 09)', async ({
  page,
}) => {
  test.skip(!process.env.E2E_AGENT, 'needs the real model: set E2E_AGENT=1 (and NRP_API_KEY on the backend)')
  await createProject(page, `e2e plan ${Date.now()}`)
  await page.getByLabel('Upload video files').setInputFiles(FIXTURE)
  await page.getByLabel('Asset clip.mp4').hover()
  await page.getByRole('button', { name: 'Add clip.mp4 to the timeline' }).click()
  await expect(clips(page)).toHaveCount(1)
  const savedVersion = await page
    .locator('header')
    .getByText(/^v\d+$/)
    .textContent()

  await page.getByRole('tab', { name: 'Agent' }).click()
  const box = page.getByLabel('Agent request')
  await box.focus()
  await page.keyboard.press('Shift+Tab')
  await expect(page.getByRole('radio', { name: /Plan/ })).toBeChecked()
  await box.fill('Remove everything between 0:02 and 0:04')
  await page.getByRole('button', { name: 'Propose' }).click()
  const card = page.getByRole('region', { name: 'Proposal review' })
  await expect(card).toBeVisible({ timeout: 90_000 })

  // Review: the proposed timeline plays without saving anything.
  await card.getByRole('radio', { name: 'Proposed' }).click()
  await expect(page.getByText('Proposed (not saved)').first()).toBeVisible()
  await expect(clips(page)).toHaveCount(2)
  for (const seconds of [1.9, 2.0, 2.1]) await clickRuler(page, seconds) // scrub around the cut
  await expect(page.locator('header').getByText(/^v\d+$/)).toHaveText(savedVersion!)
  await card.getByRole('radio', { name: 'Current' }).click()
  await expect(clips(page)).toHaveCount(1)

  // Apply saves exactly the reviewed result as one undo group.
  await card.getByRole('button', { name: 'Apply' }).click()
  await expect(card).toBeHidden()
  await expect(clips(page)).toHaveCount(2)
  await page.getByRole('button', { name: 'Undo agent edit' }).click()
  await expect(clips(page)).toHaveCount(1)
  await expect(clips(page).first()).toHaveAccessibleName(/0:00 to 0:06/)
})

test('moves a clip to an occupied upper track and undoes both rows', async ({ page }) => {
  await createProject(page, `e2e tracks ${Date.now()}`)
  await page.getByLabel('Upload video files').setInputFiles(FIXTURE)
  const asset = page.getByLabel('Asset clip.mp4')
  await asset.hover()
  await page.getByRole('button', { name: 'Add clip.mp4 to the timeline' }).click()
  await expect(clips(page)).toHaveCount(1)
  await page.getByRole('button', { name: '+ Track' }).click()
  await page.getByRole('menuitem', { name: 'Video' }).click()
  const upper = page.getByRole('list', { name: 'Video 2 track' })
  await asset.dragTo(upper, { targetPosition: { x: 40, y: 32 } })
  await expect(upper.getByRole('button')).toHaveCount(1)

  const source = (await clips(page).first().boundingBox())!
  const target = (await upper.boundingBox())!
  await page.mouse.move(source.x + 15, source.y + 20)
  await page.mouse.down()
  await page.mouse.move(target.x + 45, target.y + 20, { steps: 8 })
  await page.mouse.up()
  await expect(clips(page)).toHaveCount(0)
  await expect(upper.getByRole('button')).toHaveCount(2)
  await page.getByRole('button', { name: 'Undo', exact: true }).click()
  await expect(clips(page)).toHaveCount(1)
  await expect(upper.getByRole('button')).toHaveCount(1)
})
