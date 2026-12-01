"""A tiny synchronous API client shared by the demo scripts."""

import os
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

import httpx

BASE_URL = os.environ.get("API_URL", "http://localhost:8000")
OUT_DIR = Path(os.environ.get("DEMO_DIR", "/tmp/demo"))


class Api:
    def __init__(self, base_url: str = BASE_URL) -> None:
        self.http = httpx.Client(base_url=base_url, timeout=120)

    def call(self, method: str, path: str, **kwargs: Any) -> Any:
        response = self.http.request(method, path, **kwargs)
        if response.status_code >= 400:
            sys.exit(f"{method} {path} -> {response.status_code}: {response.text}")
        return (
            response.json()
            if response.content and "json" in response.headers.get("content-type", "")
            else response
        )

    def create_project(self, name: str, **settings: int) -> dict[str, Any]:
        project: dict[str, Any] = self.call("POST", "/projects", json={"name": name, **settings})
        return project

    def upload(self, project_id: str, path: Path) -> dict[str, Any]:
        with path.open("rb") as handle:
            asset: dict[str, Any] = self.call(
                "POST",
                f"/projects/{project_id}/assets",
                files={"file": (path.name, handle, "video/mp4")},
            )
        return asset

    def edit(self, project_id: str, version: int, *operations: dict[str, Any]) -> dict[str, Any]:
        body: dict[str, Any] = self.call(
            "POST",
            f"/projects/{project_id}/operations",
            json={"base_version": version, "operations": list(operations)},
        )
        return body

    def wait_for_job(self, job_id: str, timeout_s: float = 600) -> dict[str, Any]:
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            job: dict[str, Any] = self.call("GET", f"/jobs/{job_id}")
            if job["status"] in ("succeeded", "failed"):
                return job
            progress = job.get("progress")
            print(f"  job {job['kind']} {job['status']}" + (f" {progress:.0%}" if progress else ""))
            time.sleep(2)
        sys.exit(f"job {job_id} did not finish in {timeout_s} s")

    def export(self, project_id: str, version: int, out: Path) -> Path:
        job_id = self.call(
            "POST", f"/projects/{project_id}/exports", json={"base_version": version}
        )["job_id"]
        job = self.wait_for_job(job_id)
        if job["status"] != "succeeded":
            sys.exit(f"export failed: {job['error']}")
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(self.http.get(f"/jobs/{job_id}/output").content)
        return out


def op(name: str, **params: Any) -> dict[str, Any]:
    return {"op": name, "params": params}


def make_clip(
    path: Path, color: str, seconds: float, size: str = "1280x720", audio: bool = True
) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    args = [
        "ffmpeg",
        "-v",
        "error",
        "-y",
        "-f",
        "lavfi",
        "-i",
        f"testsrc2=s={size}:r=30:d={seconds}",
    ]
    args += ["-f", "lavfi", "-i", f"color=c={color}:s={size}:r=30:d={seconds}"]
    # A moving test pattern tinted with the clip colour, so order and timing are visible.
    filters = "[1:v]format=yuva420p,colorchannelmixer=aa=0.5[tint];[0:v][tint]overlay[v]"
    if audio:
        args += ["-f", "lavfi", "-i", f"sine=frequency=440:duration={seconds}"]
    args += ["-filter_complex", filters, "-map", "[v]"]
    if audio:
        args += ["-map", "2:a", "-c:a", "aac", "-shortest"]
    subprocess.run([*args, "-c:v", "libx264", "-pix_fmt", "yuv420p", str(path)], check=True)
    return path


def describe(path: Path) -> str:
    return subprocess.run(
        [
            "ffprobe",
            "-v",
            "error",
            "-show_entries",
            "format=duration:stream=codec_name,width,height,avg_frame_rate",
            "-of",
            "compact",
            str(path),
        ],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()


def timeline(document: dict[str, Any]) -> str:
    from app.domain.document import ProjectDocument
    from app.domain.notation import format_timeline

    return format_timeline(ProjectDocument.model_validate(document))
