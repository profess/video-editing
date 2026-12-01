# Same Playwright version as frontend/ (1.65.0); the image ships Node and Chromium for arm64 and amd64.
FROM mcr.microsoft.com/playwright:v1.65.0-noble
RUN apt-get update && apt-get install -y --no-install-recommends ffmpeg python3 fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /spike
COPY package.json ./
RUN npm install --no-audit --no-fund
COPY . .
