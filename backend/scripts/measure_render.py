"""Measure compositor renders (plan 07-a2 §4.5): wall time, × real time and the renderer's peak
memory for a one-clip document of up to 60 s per source, at 1920×1080 60 fps (and at the
source's own size for sources larger than that).

With the stack and the renderer running, in the backend container, with the plans folder
mounted for the report:

    docker compose up -d renderer
    docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/plans:/plans" backend \\
        python -m scripts.measure_render [--no-4k] [files...]

Files given are uploaded through the API first (into a "measure-render" project) and their
media jobs awaited. Then every /data/media/*/original.* whose intermediate is ready is
measured, plus A3's generated 4K60 clip (uploaded the same way) unless --no-4k. Each render is
sent **directly** to the renderer (`POST /renders`) with the running backend's intermediate
URLs; the output is PUT to a throwaway server this script runs on its own container IP, so no
export job is involved. The table is written into
`plans/results/07-a2-compositor-renderer-<date>.md` between the `measure_render` markers.
"""

import asyncio
import datetime
import os
import socket
import sys
import tempfile
import threading
import time
from dataclasses import dataclass
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import ClassVar

import httpx

from app.config import get_settings
from app.db.session import make_engine, make_session_factory
from app.domain.document import AssetInfo, ProjectSettings, VideoClip, new_document
from app.domain.media import IntermediateData
from app.domain.types import AssetId, ClipId, Ms
from app.render.payload import render_payload
from app.services import media
from app.services.projects import asset_info, get_asset
from scripts.client import Api
from scripts.measure_media import generate_4k

DATA = Path("/data")
RESULTS_DIR = Path(__file__).resolve().parents[2] / "plans" / "results"
API_URL = os.environ.get("API_URL", "http://backend:8000")
RENDERER_URL = os.environ.get("RENDERER_URL", "http://renderer:8300")
DOCUMENT_MS = 60_000
BEGIN, END = "<!-- measure_render -->", "<!-- /measure_render -->"


@dataclass
class Row:
    source: str
    facts: str
    output: str
    seconds: float
    realtime: float
    size_mb: float
    peak_mb: float | None
    outcome: str


class Sink(BaseHTTPRequestHandler):
    """Accepts the renderer's PUT and counts the bytes (the output is thrown away)."""

    received: ClassVar[dict[str, int]] = {}

    def do_PUT(self) -> None:
        remaining = int(self.headers.get("content-length", "0"))
        size = 0
        while remaining > 0:
            chunk = self.rfile.read(min(remaining, 1 << 20))
            if not chunk:
                break
            size += len(chunk)
            remaining -= len(chunk)
        Sink.received[self.path] = size
        self.send_response(204)
        self.end_headers()

    def log_message(self, *args: object) -> None:
        pass


def start_sink() -> str:
    server = ThreadingHTTPServer(("0.0.0.0", 0), Sink)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return f"http://{socket.gethostbyname(socket.gethostname())}:{server.server_address[1]}"


def upload(api: Api, project_id: str, path: Path) -> None:
    """Upload, then wait for every unfinished job of the project (media and analysis), so
    they don't share the CPU with the renders."""
    asset = api.upload(project_id, path)
    print(f"uploaded {path.name} -> {asset['id']}", flush=True)
    for job in api.call("GET", f"/projects/{project_id}/jobs"):
        if job["status"] not in ("succeeded", "failed"):
            done = api.wait_for_job(job["id"], timeout_s=3600)
            print(f"  {done['kind']} job {done['status']}", flush=True)
            if done["kind"] == "media" and done["status"] != "succeeded":
                sys.exit(f"the media job of {path.name} failed: {done['error']}")


async def ready_sources() -> list[tuple[AssetId, IntermediateData, str, AssetInfo]]:
    """Every uploaded original whose intermediate is ready: (id, intermediate, label, info)."""
    engine = make_engine(get_settings().database_url)
    sources: list[tuple[AssetId, IntermediateData, str, AssetInfo]] = []
    try:
        async with make_session_factory(engine)() as session:
            for original in sorted(DATA.glob("media/*/original.*")):
                asset_id = AssetId(original.parent.name)
                data = await media.load_media(session, asset_id, "intermediate")
                if data is None or data.video_key is None:
                    continue
                row = await get_asset(session, asset_id)
                sources.append((asset_id, data, row.original_filename, asset_info(row)))
    finally:
        await engine.dispose()
    return sources


def render(payload: dict[str, object], seconds_of_media: float) -> tuple[float, dict[str, object]]:
    """POST /renders, poll until final; return (wall seconds, final status). A renderer that
    goes away (e.g. its container was OOM-killed) is a failed row, not a crashed script."""
    started = time.monotonic()
    try:
        return _render(payload, seconds_of_media, started)
    except httpx.HTTPError as err:
        return time.monotonic() - started, {"status": "failed", "error": f"renderer gone: {err}"}


def _render(
    payload: dict[str, object], seconds_of_media: float, started: float
) -> tuple[float, dict[str, object]]:
    with httpx.Client(base_url=RENDERER_URL, timeout=30) as client:
        response = client.post("/renders", json=payload)
        if response.status_code != 202:
            return time.monotonic() - started, {"status": "failed", "error": response.json()}
        render_id = response.json()["render_id"]
        deadline = started + 300 + 4 * seconds_of_media
        while True:
            status: dict[str, object] = client.get(f"/renders/{render_id}").json()
            if status["status"] != "running":
                return time.monotonic() - started, status
            if time.monotonic() > deadline:
                client.delete(f"/renders/{render_id}")
                return time.monotonic() - started, {"status": "failed", "error": "timeout"}
            time.sleep(1)


def measure(
    asset_id: AssetId, data: IntermediateData, label: str, info: AssetInfo, sink: str
) -> list[Row]:
    settings = get_settings()
    duration = min(DOCUMENT_MS, info.duration_ms)
    facts = (
        f"intermediate {data.width}×{data.height} {data.fps_num / data.fps_den:.2f} fps, "
        f"clip {duration / 1000:.1f} s"
    )
    outputs = [ProjectSettings()]
    if data.width * data.height > 1920 * 1080:
        outputs.append(ProjectSettings(width=min(data.width, 3840), height=min(data.height, 2160)))
    rows = []
    for out in outputs:
        doc = new_document(out, "main", "text")
        doc.main_track.clips.append(
            VideoClip(
                id=ClipId("c1"),
                asset_id=asset_id,
                timeline_start_ms=Ms(0),
                source_in_ms=Ms(0),
                source_out_ms=Ms(duration),
            )
        )
        job = f"measure-{asset_id[:8]}-{out.width}"
        payload = render_payload(
            doc, {asset_id: data}, {asset_id: info}, settings.backend_internal_url, job
        )
        payload["output"] = {"upload_url": f"{sink}/{job}.mp4"}
        wall, status = render(payload, duration / 1000)
        stats = status.get("stats") or {}
        peak = stats.get("peak_memory_bytes") if isinstance(stats, dict) else None
        outcome = "ok" if status["status"] == "succeeded" else f"failed: {status.get('error')}"
        size = Sink.received.get(f"/{job}.mp4", 0)
        rows.append(
            Row(
                label,
                facts,
                f"{out.width}×{out.height} {out.fps} fps",
                wall,
                duration / 1000 / wall,
                size / 1e6,
                peak / 1e6 if isinstance(peak, int | float) else None,
                outcome,
            )
        )
        print(rows[-1], flush=True)
    return rows


def table(rows: list[Row]) -> str:
    today = datetime.date.today().isoformat()
    lines = [
        f"Measured {today} by `backend/scripts/measure_render.py`. Wall time = `POST /renders` "
        "to final status (Chromium start, media download, audio mix, frames, FFmpeg mux, "
        "upload); × real time = clip duration / wall time; peak memory = the renderer "
        "container's highest `memory.current` during the render (includes page cache and "
        "`/dev/shm`).",
        "",
        "| Source | Facts | Output | Wall time | × real time | MP4 size | Peak memory | Outcome |",
        "|---|---|---|---|---|---|---|---|",
    ]
    for r in rows:
        peak = f"{r.peak_mb:.0f} MB" if r.peak_mb is not None else "–"
        lines.append(
            f"| {r.source} | {r.facts} | {r.output} | {r.seconds:.1f} s | {r.realtime:.2f}× | "
            f"{r.size_mb:.1f} MB | {peak} | {r.outcome} |"
        )
    return "\n".join(lines)


def report(rows: list[Row]) -> Path:
    path = RESULTS_DIR / f"07-a2-compositor-renderer-{datetime.date.today().isoformat()}.md"
    block = f"{BEGIN}\n{table(rows)}\n{END}"
    text = path.read_text(encoding="utf-8") if path.exists() else ""
    if BEGIN in text and END in text:
        head, rest = text.split(BEGIN, 1)
        text = head + block + rest.split(END, 1)[1]
    else:
        text = (
            text or "# A2 compositor renderer results\n"
        ) + f"\n## Render measurements\n\n{block}\n"
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    return path


def main(args: list[str]) -> None:
    with_4k = "--no-4k" not in args
    files = [Path(a) for a in args if a != "--no-4k"]
    api = Api(API_URL)
    with tempfile.TemporaryDirectory(prefix="measure-render-") as tmp:
        if with_4k:
            files.append(generate_4k(Path(tmp) / "generated-4k60-noise.mp4"))
        if files:
            project = api.create_project("measure-render")
            for path in files:
                upload(api, project["id"], path)
    sink = start_sink()
    rows: list[Row] = []
    for asset_id, data, label, info in asyncio.run(ready_sources()):
        rows += measure(asset_id, data, label, info, sink)
    print(f"report: {report(rows)}")


if __name__ == "__main__":
    main(sys.argv[1:])
