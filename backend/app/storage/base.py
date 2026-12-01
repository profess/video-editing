"""Storage interface: every read and write of media and outputs goes through this (plan §4.4).

Keys are relative, slash-separated paths such as `media/{asset_id}/original.mp4`. No code
outside `app/storage/` builds file paths to media.
"""

from collections.abc import AsyncIterator
from contextlib import AbstractAsyncContextManager
from pathlib import Path
from typing import Protocol


class InvalidKey(ValueError):
    pass


def validate_key(key: str) -> str:
    """Reject absolute keys, empty segments, and parent-directory traversal."""
    if not key or key.startswith("/") or "\\" in key:
        raise InvalidKey(f"invalid storage key {key!r}")
    parts = key.split("/")
    if any(part in ("", ".", "..") for part in parts):
        raise InvalidKey(f"invalid storage key {key!r}")
    return key


class Storage(Protocol):
    async def write_stream(self, key: str, chunks: AsyncIterator[bytes], max_bytes: int) -> int:
        """Write chunks to `key`; raise FileTooLarge (and leave nothing) past max_bytes."""
        ...

    def local_path(self, key: str) -> AbstractAsyncContextManager[Path]:
        """A local filesystem path for `key` for the duration of the context (for FFmpeg)."""
        ...

    def new_local_file(self, key: str) -> AbstractAsyncContextManager[Path]:
        """A local path to write; on clean exit the file is stored at `key`."""
        ...

    async def move(self, src_key: str, dst_key: str) -> None: ...

    async def exists(self, key: str) -> bool: ...

    async def delete(self, key: str) -> None: ...

    async def delete_prefix(self, prefix: str) -> None: ...

    def free_bytes(self) -> int:
        """Free space where new files are written (for guards before large writes)."""
        ...

    def response_path(self, key: str) -> Path:
        """Path to serve with a range-capable FileResponse (local storage only for now)."""
        ...
