import { expect, test } from '@playwright/test'

// A full ranked match in a real browser (plans/16 §8): queue → bot → arena → submit → judged → Elo → leaderboard.
test('play a ranked match against a bot end to end', async ({ page }) => {
  const username = `e2e_${Date.now()}`
  await page.goto('/login')
  await page.getByRole('tab', { name: 'Create account' }).click()
  await page.getByLabel(/username/i).fill(username)
  await page.getByLabel(/password/i).fill('password123')
  await page.getByRole('button', { name: 'Create account' }).click()

  await page.getByRole('button', { name: 'Play ranked' }).click()
  await expect(page.getByText(/finding an opponent/i)).toBeVisible()
  await page.waitForURL(/\/play\/\d+/, { timeout: 30_000 })

  // Arena: countdown, your editor with the 400-char budget, and the bot's masked panel.
  await expect(page.getByRole('timer')).toBeVisible()
  await expect(page.getByText('0 / 400 characters')).toBeVisible()
  const opponent = page.getByLabel(/prompt, hidden until the match ends/i)
  await expect(opponent).toBeVisible()
  await expect(page.getByText('bot', { exact: true })).toBeVisible()

  await page.getByLabel(/your prompt/i).fill('Output raw JSON only. Follow every rule in the instructions.')
  await page.getByRole('button', { name: 'Submit prompt' }).click()
  await page.waitForURL(/\/matches\/\d+/)

  // Waits for the bot to submit (within the short demo timer), judging, and Elo.
  await expect(page.getByText(/You won|You lost|Draw/).first()).toBeVisible({ timeout: 90_000 })
  await expect(page.getByText(/→ \d{3,4}/)).toBeVisible() // rating change shown
  await expect(page.getByText('Both prompts')).toBeVisible()

  await page.getByRole('link', { name: 'History' }).click()
  await expect(page.getByRole('cell', { name: 'Ranked' }).first()).toBeVisible()
  await page.getByRole('link', { name: 'Leaderboard' }).click()
  await expect(page.getByText('bot_silver')).toBeVisible()
})
