"""Checker for the headless export spike (plan 07-0 §5): C1, C2, C3, C5 on one MP4, and C6
(`--compare a.mp4 b.mp4`). Pure stdlib + ffmpeg/ffprobe. Exit code 0 when everything passes.

The test document (§3): A = barcode_a source 5-35 s at 0-30 s; B = barcode_b source 0-30 s at
30-60 s; C = barcode_c source 10-30 s at 15-35 s, scaled 0.4 at (1152, 324), opacity 0.8.
"""

import array
import json
import math
import subprocess
import sys

FPS, FRAMES, W = 30, 1800, 1920
CELL, BITS = 96, 16
C_X, C_Y, C_SCALE = 1152, 324, 0.4
FLASH_PIXEL = (100, 900)
RATE = 48000
CLICK_LEVEL = 0.6
TONE_RMS = 0.251 / math.sqrt(2)


def ffmpeg_bytes(path: str, *args: str) -> bytes:
    return subprocess.run(
        ["ffmpeg", "-v", "error", "-i", path, *args, "-"], check=True, capture_output=True
    ).stdout


def gray_rows(path: str, x: int, y: int, w: int) -> list[bytes]:
    raw = ffmpeg_bytes(path, "-vf", f"format=gray,crop={w}:1:{x}:{y}", "-f", "rawvideo")
    return [raw[i : i + w] for i in range(0, len(raw), w)]


def decode(row: bytes, centers: list[float]) -> int:
    return sum((1 << k) for k, c in enumerate(centers) if row[int(c)] > 128)


def expected_main(n: int) -> int:
    return 150 + n if n < 900 else n - 900


def expected_c(n: int) -> int | None:
    return 300 + (n - 450) if 450 <= n < 1050 else None


def barcodes(path: str) -> tuple[list[int], list[int | None]]:
    main_centers = [CELL * k + CELL / 2 for k in range(BITS)]
    main = [decode(r, main_centers) for r in gray_rows(path, 0, CELL // 2, CELL * BITS)]
    c_w = int(W - C_X)
    c_centers = [(CELL * k + CELL / 2) * C_SCALE for k in range(BITS)]
    c_rows = gray_rows(path, C_X, C_Y + int(CELL * C_SCALE / 2), c_w)
    c = [decode(r, c_centers) if expected_c(n) is not None else None for n, r in enumerate(c_rows)]
    return main, c


def flash_frames(path: str) -> list[int]:
    x, y = FLASH_PIXEL
    return [n for n, row in enumerate(gray_rows(path, x, y, 1)) if row[0] > 200]


def left_channel(path: str) -> array.array:
    raw = ffmpeg_bytes(path, "-vn", "-af", "pan=mono|c0=c0", "-ar", str(RATE), "-f", "s16le")
    samples = array.array("h")
    samples.frombytes(raw)
    return samples


def click_onsets(samples: array.array) -> list[float]:
    limit = int(CLICK_LEVEL * 32767)
    onsets: list[int] = []
    for i, s in enumerate(samples):
        if abs(s) > limit and (not onsets or i - onsets[-1] > RATE // 10):
            onsets.append(i)
    return [i / RATE for i in onsets]


def rms_db(samples: array.array, start: float, end: float, clicks: list[float]) -> float:
    total, count = 0.0, 0
    for i in range(int(start * RATE), int(end * RATE)):
        t = i / RATE
        if any(abs(t - c) < 0.03 for c in clicks):
            continue
        v = samples[i] / 32768
        total += v * v
        count += 1
    return 20 * math.log10(math.sqrt(total / count))


def probe(path: str) -> dict:
    out = subprocess.run(
        ["ffprobe", "-v", "error", "-print_format", "json", "-show_streams", "-show_format", path],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    return json.loads(out)


def moov_before_mdat(path: str) -> bool:
    with open(path, "rb") as handle:
        order = []
        while len(order) < 8:
            header = handle.read(8)
            if len(header) < 8:
                break
            size, kind = int.from_bytes(header[:4], "big"), header[4:].decode("latin1")
            if size == 1:
                size = int.from_bytes(handle.read(8), "big") - 8
            order.append(kind)
            handle.seek(size - 8, 1)
        return "moov" in order and "mdat" in order and order.index("moov") < order.index("mdat")


def check(path: str) -> tuple[bool, dict]:
    results: dict[str, object] = {}

    # C5 output validity
    info = probe(path)
    video = next(s for s in info["streams"] if s["codec_type"] == "video")
    audio = next((s for s in info["streams"] if s["codec_type"] == "audio"), {})
    num, den = video["avg_frame_rate"].split("/")
    duration = float(info["format"]["duration"])
    c5 = {
        "video": f"{video['codec_name']} {video.get('profile')} {video['pix_fmt']} "
        f"{video['width']}x{video['height']} {int(num) / int(den):.3f} fps",
        "audio": f"{audio.get('codec_name')} {audio.get('channels')} ch {audio.get('sample_rate')} Hz",
        "duration_s": duration,
        "faststart": moov_before_mdat(path),
    }
    c5["pass"] = (
        video["codec_name"] == "h264"
        and video.get("profile") == "High"
        and video["pix_fmt"] == "yuv420p"
        and (video["width"], video["height"]) == (1920, 1080)
        and abs(int(num) / int(den) - FPS) < 0.01
        and abs(duration - 60) <= 1 / FPS + 0.03
        and audio.get("codec_name") == "aac"
        and audio.get("channels") == 2
        and audio.get("sample_rate") == str(RATE)
        and c5["faststart"]
    )
    results["C5"] = c5

    # C1 frame exactness
    main, over = barcodes(path)
    main_bad = [(n, v, expected_main(n)) for n, v in enumerate(main) if v != expected_main(n)]
    c_bad = [
        (n, v, expected_c(n)) for n, v in enumerate(over) if v is not None and v != expected_c(n)
    ]
    results["C1"] = {
        "frames": len(main),
        "main_mismatches": len(main_bad),
        "overlay_mismatches": len(c_bad),
        "first_mismatches": (main_bad + c_bad)[:5],
        "pass": len(main) == FRAMES and not main_bad and not c_bad,
    }

    # C2 A/V sync
    samples = left_channel(path)
    clicks = click_onsets(samples)
    flashes = flash_frames(path)
    offsets = []
    for f in flashes:
        nearest = min(clicks, key=lambda c: abs(c - f / FPS)) if clicks else math.inf
        offsets.append(nearest - f / FPS)
    expected_flashes = [n for n in range(FRAMES) if expected_main(n) % 60 == 0]
    results["C2"] = {
        "flashes": len(flashes),
        "clicks": len(clicks),
        "expected": len(expected_flashes),
        "max_offset_ms": round(max((abs(o) for o in offsets), default=math.inf) * 1000, 2),
        "first_last_offset_ms": [round(offsets[0] * 1000, 2), round(offsets[-1] * 1000, 2)]
        if offsets
        else None,
        "pass": flashes == expected_flashes
        and len(clicks) == len(flashes)
        and all(abs(o) <= 1 / FPS for o in offsets),
    }

    # C3 gain (left channel RMS in dB re full scale; clicks excluded)
    expected = {
        "A alone 2-14 s": (2, 14, 20 * math.log10(TONE_RMS)),
        "A + C 16-29 s": (16, 29, 20 * math.log10(TONE_RMS * math.sqrt(1 + 0.5**2))),
        "B alone 36-59 s": (36, 59, 20 * math.log10(TONE_RMS)),
    }
    levels = {}
    ok = True
    for label, (start, end, want) in expected.items():
        got = rms_db(samples, start, end, clicks)
        levels[label] = {"measured_db": round(got, 2), "expected_db": round(want, 2)}
        ok = ok and abs(got - want) <= 0.5
    results["C3"] = {"levels": levels, "pass": ok}

    return all(r["pass"] for r in results.values()), results  # type: ignore[index]


def compare(a: str, b: str) -> tuple[bool, dict]:
    ma, ca = barcodes(a)
    mb, cb = barcodes(b)
    clicks_a, clicks_b = click_onsets(left_channel(a)), click_onsets(left_channel(b))
    same_clicks = len(clicks_a) == len(clicks_b) and all(
        abs(x - y) < 0.001 for x, y in zip(clicks_a, clicks_b, strict=True)
    )
    ok = ma == mb and ca == cb and same_clicks
    return ok, {"C6": {"same_barcodes": ma == mb and ca == cb, "same_clicks": same_clicks, "pass": ok}}


if __name__ == "__main__":
    if sys.argv[1] == "--compare":
        passed, report = compare(sys.argv[2], sys.argv[3])
    else:
        passed, report = check(sys.argv[1])
    print(json.dumps(report, indent=1))
    print("PASS" if passed else "FAIL")
    sys.exit(0 if passed else 1)
