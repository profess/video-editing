"""Sub-goal A end to end against a running API: upload, every v1 operation, undo/redo, export.

docker compose up -d --build
docker compose exec backend make demo-manual
"""

from scripts.client import OUT_DIR, Api, describe, make_clip, op, timeline


def main() -> None:
    api = Api()
    print("1. create project and upload three clips (landscape, vertical, no audio)")
    project = api.create_project("manual demo")
    pid = project["id"]
    landscape = api.upload(pid, make_clip(OUT_DIR / "landscape.mp4", "red", 6))
    vertical = api.upload(pid, make_clip(OUT_DIR / "vertical.mp4", "blue", 4, size="720x1280"))
    silent = api.upload(pid, make_clip(OUT_DIR / "silent.mp4", "green", 4, audio=False))

    print("2. apply every v1 operation")
    body = api.edit(
        pid,
        1,
        op("add_clip", asset_id=landscape["id"]),
        op("add_clip", asset_id=vertical["id"]),
        op("add_clip", asset_id=silent["id"], timeline_start_ms=11000),
    )
    c_land, c_vert, c_silent = (r["created_ids"][0] for r in body["results"])
    body = api.edit(pid, body["version"], op("split_clip", clip_id=c_land, at_ms=3000))
    tail = body["results"][0]["created_ids"][0]
    body = api.edit(
        pid,
        body["version"],
        op("delete_clip", clip_id=tail, ripple=True),
        op("move_clip", clip_id=c_silent, timeline_start_ms=0, make_room=True),
        op("trim_clip", clip_id=c_vert, source_in_ms=1000, ripple=True),
        op(
            "add_text",
            text="Manual demo",
            timeline_start_ms=0,
            duration_ms=2000,
            style={"position": "center", "font_size": 96, "background": True},
        ),
    )
    title = body["results"][3]["created_ids"][0]
    body = api.edit(pid, body["version"], op("update_text", text_id=title, text="Sprint 1"))
    body = api.edit(
        pid,
        body["version"],
        op("add_text", text="temporary", timeline_start_ms=0, duration_ms=500),
    )
    temp = body["results"][0]["created_ids"][0]
    body = api.edit(pid, body["version"], op("delete_text", text_id=temp))
    print(timeline(body["document"]))

    print("3. undo and redo the last edit")
    undone = api.call("POST", f"/projects/{pid}/undo", json={"base_version": body["version"]})
    redone = api.call("POST", f"/projects/{pid}/redo", json={"base_version": undone["version"]})
    assert redone["document"] == body["document"], "redo did not restore the document"

    print("4. export")
    out = api.export(pid, redone["version"], OUT_DIR / "manual.mp4")
    print(f"exported {out}\n{describe(out)}")


if __name__ == "__main__":
    main()
