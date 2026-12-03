# Renderer service (plans/07-a2 §2.5). Build context: the repo root (npm workspaces).
# Same Playwright as frontend/ (1.65.0); the image ships Node and Chromium for arm64 and amd64.
FROM mcr.microsoft.com/playwright:v1.65.0-noble
RUN apt-get update \
    && apt-get install -y --no-install-recommends ffmpeg fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY package.json package-lock.json ./
COPY compositor/package.json compositor/
COPY frontend/package.json frontend/
COPY renderer/package.json renderer/
RUN npm ci -w @editor/renderer -w @editor/compositor --no-audit --no-fund
COPY compositor/ compositor/
COPY renderer/ renderer/
RUN npm run build:page -w @editor/renderer
WORKDIR /app/renderer
ENV PORT=8300
EXPOSE 8300
CMD ["npx", "tsx", "src/server.ts"]
