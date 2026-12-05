"""Track operations (plans/07-a1 §4.6): add, delete, update, and reorder tracks.

Track list order is the visual stacking order, bottom to top; the first video track is the
main track.
"""

from typing import Literal

from pydantic import BaseModel, Field

from app.domain.document import AnyTrack, AudioTrack, OverlayTrack, ProjectDocument, VideoTrack
from app.domain.types import TrackId
from app.operations.common import check_unlocked, find_track
from app.operations.registry import EditContext, OperationError, OperationResult, operation

TrackName = str


class AddTrackParams(BaseModel):
    """Add an empty track. A video track goes directly above the topmost video track (below
    overlay tracks) unless index is given; an overlay track goes on top; an audio track goes at
    the end (audio is mixed, so its position doesn't matter). Returns its id."""

    kind: Literal["video", "audio", "overlay"] = Field(
        description="video (clips), audio (sound only), or overlay (text)."
    )
    name: TrackName | None = Field(
        default=None,
        min_length=1,
        max_length=64,
        description='Defaults to "Video N", "Audio N" or "Overlay N".',
    )
    index: int | None = Field(
        default=None, ge=0, description="Position in the track list (0 = bottom)."
    )
    sync_lock: bool = Field(default=True, description="Move with ripple edits on other tracks.")


@operation("add_track", AddTrackParams)
def add_track(doc: ProjectDocument, p: AddTrackParams, ctx: EditContext) -> OperationResult:
    op = "add_track"
    count = sum(1 for t in doc.tracks if t.kind == p.kind) + 1
    track_id = TrackId(ctx.new_id())
    track: AnyTrack
    if p.kind == "audio":
        track = AudioTrack(id=track_id, name=p.name or f"Audio {count}", sync_lock=p.sync_lock)
        default_index = len(doc.tracks)
    elif p.kind == "video":
        track = VideoTrack(id=track_id, name=p.name or f"Video {count}", sync_lock=p.sync_lock)
        last_video = max(i for i, t in enumerate(doc.tracks) if isinstance(t, VideoTrack))
        default_index = last_video + 1
    else:
        track = OverlayTrack(id=track_id, name=p.name or f"Overlay {count}", sync_lock=p.sync_lock)
        default_index = len(doc.tracks)
    index = default_index if p.index is None else p.index
    if index > len(doc.tracks):
        raise OperationError(
            op, "index_out_of_range", f"index must be 0..{len(doc.tracks)}", field="index"
        )
    doc.tracks.insert(index, track)
    return OperationResult(doc, [track_id])


class NewClipTrackParams(BaseModel):
    """Create a track for this clip as part of its placement."""

    kind: Literal["video", "audio"]
    name: TrackName | None = Field(default=None, min_length=1, max_length=64)


class DeleteTrackParams(BaseModel):
    """Delete a track. A track with clips or items needs force=true. The last video track
    cannot be deleted; deleting the main track makes the next video track the main track."""

    track_id: TrackId = Field(description="Id of the track to delete.")
    force: bool = Field(default=False, description="Delete even if the track is not empty.")


@operation("delete_track", DeleteTrackParams)
def delete_track(doc: ProjectDocument, p: DeleteTrackParams, ctx: EditContext) -> OperationResult:
    op = "delete_track"
    if ctx.actor == "agent" and p.force:
        raise OperationError(
            op, "agent_force_delete_not_allowed", "the agent can delete only empty tracks", "force"
        )
    track = find_track(doc, op, p.track_id)
    check_unlocked(op, track)
    if isinstance(track, VideoTrack) and len(doc.video_tracks) == 1:
        raise OperationError(
            op, "last_video_track", "a project needs at least one video track", field="track_id"
        )
    content: list[object] = list(track.items if isinstance(track, OverlayTrack) else track.clips)
    if content and not p.force:
        advice = (
            "delete or move its items first"
            if ctx.actor == "agent"
            else "pass force=true to delete it"
        )
        raise OperationError(
            op,
            "track_not_empty",
            f"track {track.name!r} has {len(content)} item(s); {advice}",
            field="force",
        )
    doc.tracks.remove(track)
    return OperationResult(doc)


class UpdateTrackParams(BaseModel):
    """Rename a track, lock or unlock it, or turn its sync-lock on or off. Only the given
    fields change. Works on locked tracks (that is how they are unlocked)."""

    track_id: TrackId = Field(description="Id of the track to change.")
    name: TrackName | None = Field(default=None, min_length=1, max_length=64)
    hidden: bool | None = Field(default=None, description="Hide picture or overlays.")
    muted: bool | None = Field(default=None, description="Silence track audio.")
    locked: bool | None = Field(default=None, description="Locked tracks cannot be edited.")
    sync_lock: bool | None = Field(
        default=None, description="Move with ripple edits made on other tracks."
    )


@operation("update_track", UpdateTrackParams)
def update_track(doc: ProjectDocument, p: UpdateTrackParams, ctx: EditContext) -> OperationResult:
    op = "update_track"
    track = find_track(doc, op, p.track_id)
    if all(value is None for value in (p.name, p.locked, p.sync_lock, p.hidden, p.muted)):
        raise OperationError(op, "nothing_to_change", "give at least one field to change")
    if p.hidden is not None:
        if isinstance(track, AudioTrack):
            raise OperationError(
                op, "track_kind_mismatch", "audio tracks cannot be hidden", "hidden"
            )
        track.hidden = p.hidden
    if p.muted is not None:
        if isinstance(track, OverlayTrack):
            raise OperationError(
                op, "track_kind_mismatch", "overlay tracks cannot be muted", "muted"
            )
        track.muted = p.muted
    if p.name is not None:
        track.name = p.name
    if p.locked is not None:
        track.locked = p.locked
    if p.sync_lock is not None:
        track.sync_lock = p.sync_lock
    return OperationResult(doc)


class MoveTrackParams(BaseModel):
    """Move a track to a new position in the stacking order (0 = bottom). Moving a video
    track below the current main track makes it the main track."""

    track_id: TrackId = Field(description="Id of the track to move.")
    index: int = Field(ge=0, description="Final position in the track list.")


@operation("move_track", MoveTrackParams)
def move_track(doc: ProjectDocument, p: MoveTrackParams, ctx: EditContext) -> OperationResult:
    op = "move_track"
    track = find_track(doc, op, p.track_id)
    if p.index > len(doc.tracks) - 1:
        raise OperationError(
            op, "index_out_of_range", f"index must be 0..{len(doc.tracks) - 1}", field="index"
        )
    doc.tracks.remove(track)
    doc.tracks.insert(p.index, track)
    return OperationResult(doc)
