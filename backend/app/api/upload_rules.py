"""Publish the configured upload limit and common format examples."""

from fastapi import APIRouter, Depends

from app.api.schemas import UploadRulesOut
from app.config import Settings
from app.deps import AppDeps, get_deps
from app.media.formats import UPLOAD_EXTENSIONS, UPLOAD_LABEL

router = APIRouter()


def upload_rules(settings: Settings) -> UploadRulesOut:
    return UploadRulesOut(
        max_bytes=settings.max_upload_bytes, extensions=list(UPLOAD_EXTENSIONS), label=UPLOAD_LABEL
    )


@router.get("/upload-rules")
async def get_upload_rules(deps: AppDeps = Depends(get_deps)) -> UploadRulesOut:
    return upload_rules(deps.settings)
