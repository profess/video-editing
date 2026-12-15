"""Prepare the demo project (plan 11 §4.1): upload the talk and the B-roll, wait until both are
fully indexed, and place the talk on the main track.

Inside a one-off backend container (file paths are container paths, e.g. under /data):

    docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/data:/data" backend \\
        python -m scripts.demo_setup --talk /data/demo/talk.mp4 --broll /data/demo/broll.mp4
"""

import argparse
import asyncio
import os
import sys
import time
from pathlib import Path
from typing import Any

from app.media.probe import probe
from scripts.client import Api, op

API_URL = os.environ.get("API_URL", "http://backend:8000")
EDITOR_URL = "http://localhost:5173/projects/{id}"
POLL_S = 2.0
TIMEOUT_S = 30 * 60
MEDIA_LAYERS = ("proxy", "intermediate")
CONVERT = (
    'ffmpeg -i in.mov -vf "scale=1920:1080:force_original_aspect_ratio=decrease:'
    'force_divisible_by=2,fps=60" -c:v libx264 -preset veryfast -crf 20 -c:a aac out.mp4'
)


def warn_if_heavy(path: Path) -> None:
    """Warn (never fail) when a source is above 1080p or 60 fps: every media step is slower."""
    facts = asyncio.run(probe(path))
    fps = facts.fps_num / facts.fps_den if facts.fps_den else 0.0
    if facts.height > 1080 or fps > 60:
        print(
            f"warning: {path.name} is {facts.width}x{facts.height} at {fps:.2f} fps; "
            f"indexing will be slow. Convert it first:\n  {CONVERT}"
        )


def asset_state(asset: dict[str, Any]) -> tuple[bool, list[str]]:
    """(done, failed layers): media layers ready and analysis layers ready or skipped."""
    media: dict[str, str] = asset["media"]
    analysis: dict[str, str] = asset["analysis"]
    failed = [f"{k}" for k, v in {**media, **analysis}.items() if v == "failed"]
    done = all(media.get(k) == "ready" for k in MEDIA_LAYERS) and all(
        v in ("ready", "skipped") for v in analysis.values()
    )
    return done, failed


def wait_until_indexed(api: Api, project_id: str, names: dict[str, str]) -> None:
    deadline = time.monotonic() + TIMEOUT_S
    last = ""
    while True:
        assets: list[dict[str, Any]] = api.call("GET", f"/projects/{project_id}/assets")
        states = {a["id"]: asset_state(a) for a in assets}
        for asset in assets:
            if failed := states[asset["id"]][1]:
                sys.exit(f"{names[asset['id']]}: layer(s) failed: {', '.join(failed)}")
        line = " | ".join(
            f"{names[a['id']]}: "
            + ", ".join(f"{k} {v}" for k, v in {**a["media"], **a["analysis"]}.items())
            for a in assets
        )
        if line != last:
            print(line, flush=True)
            last = line
        if all(done for done, _ in states.values()):
            return
        if time.monotonic() > deadline:
            sys.exit(f"assets not indexed after {TIMEOUT_S // 60} minutes")
        time.sleep(POLL_S)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--talk", type=Path, required=True, help="the talking-head recording")
    parser.add_argument("--broll", type=Path, required=True, help="the B-roll clip")
    parser.add_argument("--name", default="Demo")
    args = parser.parse_args()
    for path in (args.talk, args.broll):
        if not path.is_file():
            sys.exit(f"no such file: {path}")
        warn_if_heavy(path)

    api = Api(API_URL)
    project = api.create_project(args.name, width=1920, height=1080, fps=60)
    project_id = project["id"]
    print(f"created project {project_id} ({args.name})")
    talk = api.upload(project_id, args.talk)
    broll = api.upload(project_id, args.broll)
    print(f"uploaded {args.talk.name} and {args.broll.name}; waiting for media and indexes")
    wait_until_indexed(api, project_id, {talk["id"]: args.talk.name, broll["id"]: args.broll.name})

    api.edit(project_id, project["version"], op("add_clip", asset_id=talk["id"]))
    print(f"placed {args.talk.name} on the main track")
    print(f"project id: {project_id}")
    print(f"editor: {EDITOR_URL.format(id=project_id)}")


if __name__ == "__main__":
    main()
