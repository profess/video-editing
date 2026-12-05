"""Uploading assets: stream to storage, probe inside the request, then record (plan §5.2)."""

import re
from collections.abc import AsyncIterator
from pathlib import PurePath
from typing import Protocol

from sqlalchemy.ext.asyncio import AsyncSession

from app.db.models import AssetRow
from app.domain.types import new_uuid
from app.errors import UnsupportedMedia
from app.media.probe import probe
from app.services.projects import get_project
from app.storage.base import Storage

CHUNK_BYTES = 1024 * 1024


class Upload(Protocol):
    filename: str | None

    async def read(self, size: int = -1) -> bytes: ...


async def _chunks(upload: Upload) -> AsyncIterator[bytes]:
    while chunk := await upload.read(CHUNK_BYTES):
        yield chunk


def _extension(filename: str | None) -> str:
    suffix = PurePath(filename or "").suffix.lower().lstrip(".")
    return suffix if re.fullmatch(r"[a-z0-9]{1,10}", suffix) else "bin"


async def ingest_upload(
    session: AsyncSession,
    storage: Storage,
    project_id: str,
    upload: Upload,
    max_bytes: int,
    ffprobe_bin: str,
) -> AssetRow:
    await get_project(session, project_id)
    tmp_key = f"tmp/{new_uuid()}"
    size = await storage.write_stream(tmp_key, _chunks(upload), max_bytes)
    try:
        if size == 0:
            raise UnsupportedMedia("file is empty", {"reason": "empty"})
        async with storage.local_path(tmp_key) as path:
            info = await probe(path, ffprobe_bin)
    except BaseException:
        await storage.delete(tmp_key)
        raise

    asset_id = new_uuid()
    key = f"media/{asset_id}/original.{_extension(upload.filename)}"
    await storage.move(tmp_key, key)
    row = AssetRow(
        id=asset_id,
        project_id=project_id,
        original_filename=(upload.filename or "upload")[:255],
        original_key=key,
        size_bytes=size,
        duration_ms=info.duration_ms,
        width=info.width,
        height=info.height,
        fps_num=info.fps_num,
        fps_den=info.fps_den,
        has_audio=info.has_audio,
        has_video=info.has_video,
    )
    session.add(row)
    try:
        await session.commit()
    except BaseException:
        await storage.delete_prefix(f"media/{asset_id}")
        raise
    return row
