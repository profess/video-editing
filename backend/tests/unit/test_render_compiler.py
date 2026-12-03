"""Render compiler: timeline -> FFmpeg arguments, without running FFmpeg."""

import pytest

from app.domain.types import AssetId
from app.render.compiler import RenderError, compile_export, frame_at, timeline_segments
from tests.support.dsl import ProjectBuilder, a, project, s

A1 = a("a1", s(15))
SILENT = a("silent", s(10), has_audio=False)


def compile_(builder: ProjectBuilder) -> tuple[str, list[str], dict[str, str]]:
    doc = builder.document()
    inputs = {AssetId(k): f"/media/{k}.mp4" for k in builder.assets}
    plan = compile_export(
        doc, builder.assets, inputs, output="/out/x.mp4", text_dir="/tmp/t", font_file="/f/Font.ttf"
    )
    graph = plan.args[plan.args.index("-filter_complex") + 1]
    return graph, plan.args, plan.text_files


@pytest.mark.parametrize(
    "ms, fps, frame",
    [
        (0, 60, 0),
        (1000, 60, 60),
        (16, 60, 1),
        (8, 60, 0),
        (9, 60, 1),
        (12000, 24, 288),
        (4, 240, 1),
    ],
)
def test_frame_at_rounds_to_nearest_frame(ms: int, fps: int, frame: int) -> None:
    assert frame_at(ms, fps) == frame


def test_segments_include_gaps_and_trailing_text() -> None:
    doc = (
        project()
        .clip("c1", asset=A1, src=(s(0), s(5)))
        .gap(s(2))
        .clip("c2", asset=A1, src=(s(5), s(10)))
        .text("t", "end", at=s(11), dur=s(4))
        .document()
    )
    assert [
        (seg.start_ms, seg.end_ms, seg.clip.id if seg.clip else None)
        for seg in timeline_segments(doc)
    ] == [(0, 5000, "c1"), (5000, 7000, None), (7000, 12000, "c2"), (12000, 15000, None)]


@pytest.mark.parametrize(
    "builder, expected_fragments",
    [
        pytest.param(
            project().clip("c1", asset=A1, src=(s(2), s(7))),
            [
                "[0:v:0]setpts=PTS-STARTPTS,fps=60",
                "trim=end_frame=300",
                "[0:a:0]",
                "atrim=end_sample=240000",
                "[v0][a0]concat=n=1:v=1:a=1[vcat][aout]",
                "[vcat]null[vout]",
            ],
            id="single clip",
        ),
        pytest.param(
            project()
            .clip("c1", asset=A1, src=(s(0), s(1)))
            .gap(s(1))
            .clip("c2", asset=SILENT, src=(s(0), s(1))),
            [
                "color=c=black:s=1920x1080:r=60:d=1",
                "anullsrc=r=48000:cl=stereo",
                "concat=n=3:v=1:a=1",
            ],
            id="gap and silent clip",
        ),
        pytest.param(
            project(width=1280, height=720, fps=30).clip("c1", asset=A1, src=(s(0), s(1))),
            [
                "fps=30,scale=1280:720:force_original_aspect_ratio=decrease",
                "pad=1280:720:(ow-iw)/2:(oh-ih)/2:black",
            ],
            id="letterbox to project size",
        ),
        pytest.param(
            project()
            .clip("c1", asset=A1)
            .text("t1", "Intro", at=s(0), dur=s(3), position="top", background=True),
            [
                "drawtext=fontfile=/f/Font.ttf:textfile=/tmp/t/text0.txt:expansion=none:fontsize=64",
                "fontcolor=0xFFFFFF",
                "y=h*0.08",
                "box=1:boxcolor=black@0.5",
                "enable='gte(t,0)*lt(t,3)'",
            ],
            id="text overlay",
        ),
    ],
)
def test_filter_graph_fragments(builder: ProjectBuilder, expected_fragments: list[str]) -> None:
    graph, _, _ = compile_(builder)
    for fragment in expected_fragments:
        assert fragment in graph, f"{fragment!r} not in\n{graph}"


def test_each_clip_segment_seeks_its_own_input() -> None:
    builder = (
        project().clip("c1", asset=A1, src=(s(10), s(12))).clip("c2", asset=A1, src=(s(0), s(2)))
    )
    _, args, _ = compile_(builder)
    seeks = [args[i + 1] for i, arg in enumerate(args) if arg == "-ss"]
    assert seeks == ["10", "0"]
    assert args.count("-i") == 2


def test_output_settings() -> None:
    _, args, _ = compile_(project(fps=120).clip("c1", asset=A1))
    joined = " ".join(args)
    for part in [
        "-c:v libx264 -preset medium -crf 20 -pix_fmt yuv420p",
        "-r 120",
        "-c:a aac -b:a 192k",
        "-ar 48000 -ac 2",
        "-movflags +faststart",
        "-progress pipe:1",
        "-y /out/x.mp4",
    ]:
        assert part in joined


def test_text_goes_through_text_files() -> None:
    _, _, files = compile_(project().text("t1", 'He said "hi": 100%{x}', at=s(0), dur=s(1)))
    assert files == {"text0.txt": 'He said "hi": 100%{x}'}


def test_segment_frames_sum_without_drift() -> None:
    builder = project()
    for i in range(30):
        builder.clip(f"c{i}", asset=A1, src=(s(0), 1017))  # 1.017 s each: not a whole frame count
    doc = builder.document()
    total = sum(
        frame_at(seg.end_ms, 60) - frame_at(seg.start_ms, 60) for seg in timeline_segments(doc)
    )
    assert total == frame_at(doc.duration_ms, 60)


@pytest.mark.parametrize(
    "builder, message",
    [
        (project(), "empty"),
        (project().clip("c1", asset=A1), "not available"),
        (
            project().clip("c1", asset=A1).video_track("v2", name="B-roll").clip("b1", asset=A1),
            "multi-track export is not supported yet: track B-roll",
        ),
        (
            project()
            .clip("c1", asset=A1)
            .audio_track("au", name="Music")
            .clip("m1", asset=a("m", s(5), has_video=False)),
            "audio tracks need the compositor renderer",
        ),
    ],
    ids=["empty", "missing input", "upper video track", "audio track"],
)
def test_render_errors(builder: ProjectBuilder, message: str) -> None:
    doc = builder.document()
    with pytest.raises(RenderError, match=message):
        compile_export(doc, builder.assets, {}, output="/o.mp4", text_dir="/t", font_file="/f.ttf")


def test_unsafe_paths_are_rejected() -> None:
    builder = project().text("t", "x", at=s(0), dur=s(1))
    with pytest.raises(RenderError, match="unsafe"):
        compile_export(
            builder.document(), {}, {}, output="/o.mp4", text_dir="/t", font_file="/f:x.ttf"
        )


def test_text_from_every_overlay_track_is_drawn_bottom_to_top() -> None:
    builder = (
        project()
        .clip("c1", asset=A1)
        .text("t1", "low", at=s(0), dur=s(1))
        .overlay_track("o2")
        .text("t2", "high", at=s(0), dur=s(1))
    )
    graph, _, text_files = compile_(builder)
    assert text_files == {"text0.txt": "low", "text1.txt": "high"}
    assert graph.index("text0.txt") < graph.index("text1.txt")


def test_empty_extra_video_tracks_do_not_block_export() -> None:
    graph, _, _ = compile_(project().clip("c1", asset=A1).video_track("v2"))
    assert "concat" in graph
