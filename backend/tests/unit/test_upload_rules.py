from app.api.upload_rules import upload_rules
from app.config import Settings
from app.media.formats import UPLOAD_EXTENSIONS, UPLOAD_LABEL


def test_upload_rules_use_configured_size_and_format_examples() -> None:
    rules = upload_rules(Settings(max_upload_bytes=1024))
    assert rules.max_bytes == 1024
    assert rules.extensions == list(UPLOAD_EXTENSIONS)
    assert rules.label == UPLOAD_LABEL
