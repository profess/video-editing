# Headless export spike (throwaway)

Phase 0 of [plans/07-foundations.md](../../plans/07-foundations.md). Spec: [plans/completed/07-0-headless-export-spike.md](../../plans/completed/07-0-headless-export-spike.md). Results: `plans/results/headless-export-spike-*.md`.

Not production code: excluded from CI and lint, and deleted once `renderer/` exists.

```
docker build -t export-spike spikes/headless-export
docker run --rm -v "$PWD/data/spike:/work" export-spike ./make-fixtures.sh          # fixtures + intermediates
docker run --rm -v "$PWD/data/spike:/work" export-spike ./render-reference.sh       # FFmpeg calibration render
docker run --rm -v "$PWD/data/spike:/work" export-spike python3 check.py /work/out/reference.mp4
docker run --rm -v "$PWD/data/spike:/work" export-spike node probe.mjs              # C4 decodability
docker run --rm -v "$PWD/data/spike:/work" export-spike node driver.mjs --codec h264 --encode e2 --audio a1
```
