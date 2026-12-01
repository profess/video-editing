"""Sub-goal B end to end against a running API (uses the real NRP model): agent edit + export.

docker compose up -d --build
docker compose exec backend make demo-agent
"""

import json
import sys

from scripts.client import OUT_DIR, Api, describe, make_clip, timeline

PROMPT = (
    "Remove everything between 0:10 and 0:20 "
    "and add a title that says Intro for the first 3 seconds"
)


def main() -> None:
    api = Api()
    project = api.create_project("agent demo")
    pid = project["id"]
    first = api.upload(pid, make_clip(OUT_DIR / "first.mp4", "red", 15))
    second = api.upload(pid, make_clip(OUT_DIR / "second.mp4", "blue", 20))
    body = api.edit(
        pid,
        1,
        {"op": "add_clip", "params": {"asset_id": first["id"]}},
        {"op": "add_clip", "params": {"asset_id": second["id"]}},
    )
    print("before:\n" + timeline(body["document"]))

    print(f"\nasking the agent: {PROMPT!r}")
    job_id = api.call(
        "POST", f"/projects/{pid}/agent", json={"base_version": body["version"], "prompt": PROMPT}
    )["job_id"]
    job = api.wait_for_job(job_id)
    if job["status"] != "succeeded":
        sys.exit(f"agent failed: {json.dumps(job['error'], indent=1)}")
    print(f"agent reply: {job['result']['reply']}")
    for operation in job["result"]["operations"]:
        print(f"  {operation['op']} {json.dumps(operation['params'])}")

    project = api.call("GET", f"/projects/{pid}")
    print("\nafter:\n" + timeline(project["document"]))
    out = api.export(pid, project["version"], OUT_DIR / "agent.mp4")
    print(f"\nexported {out}\n{describe(out)}")


if __name__ == "__main__":
    main()
