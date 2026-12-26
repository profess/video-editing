"""Domain primitive types: integer-millisecond times and typed ids."""

import uuid
from typing import NewType

Ms = NewType("Ms", int)
"""A time or duration in integer milliseconds. Never a float, never seconds."""

ProjectId = NewType("ProjectId", str)
AssetId = NewType("AssetId", str)
ClipId = NewType("ClipId", str)
TextId = NewType("TextId", str)
TrackId = NewType("TrackId", str)
JobId = NewType("JobId", str)


def new_uuid() -> str:
    """Return a new random UUID4 string, the format of every server-generated id."""
    return str(uuid.uuid4())
