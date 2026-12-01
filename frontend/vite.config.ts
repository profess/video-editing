/// <reference types="vitest/config" />
import path from 'node:path'
import tailwindcss from '@tailwindcss/vite'
import react from '@vitejs/plugin-react'
import { defineConfig } from 'vite'

const apiTarget = process.env.API_PROXY_TARGET ?? 'http://localhost:8000'

export default defineConfig({
  plugins: [react(), tailwindcss()],
  resolve: {
    alias: { '@': path.resolve(import.meta.dirname, './src') },
  },
  build: {
    // Vendor code (React, Radix, Router, Query, zod) is ~210 kB gzipped; the editor route is
    // lazy-loaded separately. Desktop-only app (plan 02 D6), so this limit is acceptable.
    chunkSizeWarningLimit: 800,
  },
  server: {
    host: true,
    port: 5173,
    // The browser talks to /api; the dev server forwards to the backend (no CORS needed).
    proxy: {
      '/api': {
        target: apiTarget,
        changeOrigin: true,
        rewrite: (p) => p.replace(/^\/api/, ''),
      },
    },
  },
  test: {
    globals: true,
    environment: 'jsdom',
    setupFiles: ['./src/test/setup.ts'],
    include: ['src/**/*.test.{ts,tsx}'],
    css: false,
    env: { VITE_API_BASE: 'http://localhost/api' },
    exclude: ['e2e/**', 'node_modules/**'],
  },
})
