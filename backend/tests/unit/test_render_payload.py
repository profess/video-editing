"""The renderer request built for an export (plans/07-a2 §2.6). Pure."""

from app.domain.media import IntermediateData
from app.domain.types import AssetId
from app.render.payload import assets_for_export, render_payload
from tests.support.dsl import a, project, s

V, M, UNUSED = a("v", s(4)), a("m", s(4), has_video=False), a("unused", s(4))


def data(video: bool, audio: bool) -> IntermediateData:
    return IntermediateData(
        video_key="k.mp4" if video else None,
        audio_key="k.wav" if audio else None,
        width=1920 if video else 0,
        height=1080 if video else 0,
        fps_num=30 if video else 0,
        fps_den=1 if video else 0,
        frame_count=120 if video else 0,
        size_bytes=1,
    )


def test_payload_lists_used_assets_with_their_media_urls() -> None:
    builder = project().clip("c1", asset=V).asset(UNUSED).audio_track("au").clip("m1", asset=M)
    doc, ctx = builder.build()
    assert assets_for_export(doc) == {AssetId("v"), AssetId("m")}
    payload = render_payload(
        doc,
        {AssetId("v"): data(True, True), AssetId("m"): data(False, True)},
        ctx.assets,
        "http://backend:8000/",
        "j1",
    )
    assert payload["assets"] == {
        "m": {
            "rate_num": 0, "rate_den": 0, "frame_count": 0, "width": 0, "height": 0,
            "has_video": False, "has_audio": True,
            "audio_url": "http://backend:8000/assets/m/intermediate/audio",
        },
        "v": {
            "rate_num": 30, "rate_den": 1, "frame_count": 120, "width": 1920, "height": 1080,
            "has_video": True, "has_audio": True,
            "video_url": "http://backend:8000/assets/v/intermediate/video",
            "audio_url": "http://backend:8000/assets/v/intermediate/audio",
        },
    }  # fmt: skip
    assert payload["output"] == {"upload_url": "http://backend:8000/internal/exports/j1/output"}
    assert [t["kind"] for t in payload["document"]["tracks"]] == ["video", "overlay", "audio"]
