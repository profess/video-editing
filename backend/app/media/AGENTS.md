# app/media/

## Purpose
Read facts about uploaded media with ffprobe.

## Contents
- `probe.py`: pure `parse_probe()` (video stream required, rotation-aware display size, frame rate as a rational, duration floored to ms) and async `probe()`.

## How it fits in
Used by `services/assets.py` on upload and by the export job to describe its output. Proxies/thumbnails/waveforms will live here in a later sprint.

## Gotchas
- Cover-art streams (`attached_pic`) do not count as video.
- Rotation comes from the `rotate` tag or display-matrix side data; 90/270 swap width and height.
