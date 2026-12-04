"""`GET /capabilities` (plans/07-a2 §2.7): what the document can hold, built from the code so
the compositor's contract test can check it implements exactly this."""

from typing import get_args

from fastapi import APIRouter

from app.api.schemas import CapabilitiesOut
from app.domain.document import TextItem, Track

router = APIRouter()


def capabilities() -> CapabilitiesOut:
    members = get_args(get_args(Track)[0])  # Track = Annotated[A | B | C, Field(discriminator)]
    track_kinds = [get_args(m.model_fields["kind"].annotation)[0] for m in members]
    item_kinds = list(get_args(TextItem.model_fields["kind"].annotation))
    return CapabilitiesOut(
        track_kinds=track_kinds,
        overlay_item_kinds=item_kinds,
        properties=[],
        effects=[],
        transitions=[],
    )


@router.get("/capabilities")
async def get_capabilities() -> CapabilitiesOut:
    return capabilities()
