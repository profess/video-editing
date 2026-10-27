/// <reference types="vitest/config" />
import path from 'node:path'
import tailwindcss from '@tailwindcss/vite'
import react from '@vitejs/plugin-react'
import { defineConfig } from 'vite'

export default defineConfig({
  plugins: [react(), tailwindcss()],
  resolve: { alias: { '@': path.resolve(__dirname, './src') } },
  server: {
    // Same-origin /api in dev, matching nginx in Docker.
    // ws: true so /api/ws upgrades through the dev proxy too (plans/10).
    proxy: { '/api': { target: process.env.VITE_API_PROXY ?? 'http://localhost:8000', ws: true } },
  },
  test: {
    environment: 'jsdom',
    setupFiles: ['./src/test/setup.ts'],
    // Playwright specs run against a live stack with `npm run e2e`, not under Vitest.
    include: ['src/**/*.test.{ts,tsx}'],
  },
})
