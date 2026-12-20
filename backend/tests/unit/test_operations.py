"""Operation behaviour the shared case format can't express. The happy paths, the validation
table and the one-frame minimum are shared JSON in cases/operations/operations.json (run by
test_operation_cases.py)."""

from app.operations import apply_operation
from tests.support.dsl import a, project, s


def test_operations_do_not_mutate_their_input() -> None:
    doc, ctx = (
        project()
        .clip("c1", asset=a("a1", s(15)))
        .clip("c2", asset=a("a2", s(20)))
        .clip("c3", asset=a("a3", s(10)))
        .build()
    )
    before = doc.model_dump()
    apply_operation(doc, "delete_clip", {"clip_id": "c2", "ripple": True}, ctx)
    assert doc.model_dump() == before


def test_update_text_keeps_unchanged_style_fields() -> None:
    doc, ctx = project().text("t1", "x", at=s(0), dur=s(1), color="#FF0000", font_size=90).build()
    result = apply_operation(
        doc, "update_text", {"text_id": "t1", "style": {"background": True}}, ctx
    )
    style = result.document.overlay_tracks[-1].items[0].style
    assert (style.color, style.font_size, style.background) == ("#FF0000", 90, True)
