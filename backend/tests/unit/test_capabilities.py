"""Contract with the compositor (plans/07-a2 §2.7): the committed compositor/src/capabilities.json
equals GET /capabilities, so a Python change without `npm run gen:capabilities` fails here (and
the compositor's own contract test checks it implements exactly that file)."""

import json
import os
from pathlib import Path

import pytest

from app.api.capabilities import capabilities

DEFAULT = Path(__file__).resolve().parents[3] / "compositor" / "src" / "capabilities.json"


def test_compositor_capabilities_file_matches_the_endpoint() -> None:
    path = Path(os.environ.get("CAPABILITIES_JSON", DEFAULT))
    if not path.exists():
        pytest.fail(
            f"{path} not found: run from the repo checkout, or mount ./compositor/src and set "
            "CAPABILITIES_JSON (docker-compose does this for the backend service)"
        )
    assert json.loads(path.read_text()) == capabilities().model_dump()
