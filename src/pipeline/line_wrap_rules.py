"""Line-wrapped name pairing: the first name on one line, the surname below it."""

from __future__ import annotations

from src.pipeline.name_heuristics import is_name_shape


def apply_line_wrapped_pairs(ctx, reserved: set[int]) -> None:
    """First name on one line, surname directly below in the same column."""
    tokens = ctx.tokens
    tok_feats, nbr_feats, meta_map = ctx.tok_feats, ctx.nbr_feats, ctx.meta_map
    for l_idx in range(len(ctx.ordered_line_ids) - 1):
        row_a = ctx.lines[ctx.ordered_line_ids[l_idx]]
        row_b = ctx.lines[ctx.ordered_line_ids[l_idx + 1]]
        for ia in row_a:
            if ia in reserved or not is_name_shape(tokens[ia]):
                continue
            if (
                nbr_feats[ia, 1] > 0.0
                or nbr_feats[ia, 4] > 0.0
                or nbr_feats[ia, 5] > 0.0
                or nbr_feats[ia, 6] > 0.0
                or nbr_feats[ia, 8] > 0.0
                or nbr_feats[ia, 9] > 0.0
                or tok_feats[ia, 22] > 0.0
                or meta_map[ia]["forced_type"] is not None
                or meta_map[ia]["pair_with"] is not None
            ):
                continue
            # A token that already carries the surname role must not be used a
            # second time: "Fuchs" ends one name and must not start the next.
            if tok_feats[ia, 4] > 0.0:
                continue
            ta = tokens[ia]
            for ib in row_b:
                if ib in reserved:
                    continue
                if (
                    nbr_feats[ib, 5] > 0.0
                    or nbr_feats[ib, 0] > 0.0
                    or nbr_feats[ib, 8] > 0.0
                    or meta_map[ib]["forced_type"] is not None
                    or meta_map[ib]["pair_with"] is not None
                ):
                    continue
                tb = tokens[ib]
                dy = tb.y - ta.y2
                if 0 <= dy <= max(24, int(1.8 * ta.h)) and abs(tb.x - ta.x) <= 45:
                    if is_name_shape(tb):
                        nbr_feats[ia, 8] = 1.0
                        nbr_feats[ib, 8] = 1.0
                        meta_map[ia]["pair_with"] = ib
                        meta_map[ia]["forced_type"] = "FULL_NAME"
                        meta_map[ia]["reason"] = "Line-wrapped First Name + Last Name"
                        meta_map[ib]["reason"] = "Line-wrapped First Name + Last Name"
                        break
