import { defineConfig, devices } from '@playwright/test'

// End-to-end against a running Compose stack (plans/15). Start it with the fake LLM and short timers:
//   LLM_FAKE=1 WRITING_TIME_S=20 BOT_WAIT_S=1 docker compose up -d --build
//   npm run e2e
export default defineConfig({
  testDir: './e2e',
  timeout: 120_000,
  retries: 0,
  use: {
    baseURL: process.env.E2E_BASE_URL ?? 'http://localhost:8080',
    trace: 'retain-on-failure',
  },
  projects: [{ name: 'chromium', use: { ...devices['Desktop Chrome'] } }],
})
