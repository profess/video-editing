from app.media.formats import UPLOAD_EXTENSIONS, UPLOAD_LABEL
from tests.conftest import Harness
from tests.integration.helpers import create_project


async def test_upload_rules(harness: Harness) -> None:
    response = await harness.client.get("/upload-rules")
    assert response.status_code == 200
    assert response.json() == {
        "max_bytes": harness.settings.max_upload_bytes,
        "extensions": list(UPLOAD_EXTENSIONS),
        "label": UPLOAD_LABEL,
    }


async def test_empty_upload_reports_reason(harness: Harness) -> None:
    project = await create_project(harness)
    response = await harness.client.post(
        f"/projects/{project['id']}/assets", files={"file": ("empty.mp4", b"", "video/mp4")}
    )
    assert response.status_code == 415
    assert response.json()["error"]["details"] == {"reason": "empty"}
