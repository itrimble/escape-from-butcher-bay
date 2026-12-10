"""Host-side scene stamp used by the visual verifier.

The presenter writes a 72-byte record next to each snapshot. The bytes are the
guest's level name, load refcount, request id and the number of frames
presented after that request became ready. This module decides whether that
record proves the snapshot is the level that was asked for. A missing or
undecodable record is not proof.

The 72-byte layout matches `efbb_scene_stamp_encode` in
`src/nv2a_metal_frame_marker.h`.
"""

import re
from pathlib import Path

STAMP_BYTES = 72
_NAME_AT = 28
_NAME_CAP = 40

_FPS_RE = re.compile(
    r"\[FBWIN\] presented ([0-9]+(?:\.[0-9]+)?) fps"
    r"|\[METAL PRESENT\] fps=([0-9]+(?:\.[0-9]+)?)"
)

_WARP_REQUEST_RE = re.compile(r"\[WARP\] map request -> (\S+) \(req (\d+)\)")
_WARP_READY_RE = re.compile(r"\[WARP\] scene ready -> (\S+) \(req (\d+)\)([^\n]*)")
# A host warp was queued, or a same-level warp was refused. Both end the
# stretch of log in which a scene-ready line can only be the boot's.
_WARP_BOUNDARY_RE = re.compile(
    r"\[WARP\] (?:queued ->|same-level warp ignored ->)")


def select_boot_transition(text, level):
    """Return ``(request_id, ready_line)`` for a level's boot transition.

    The title's own handover (intro package, then the playable level) is a
    scene-ready transition with no host warp in front of it. Only ready lines
    before the first queued or refused warp count: a ``same-level warp
    ignored`` is a refusal, never proof a level loaded, and anything after a
    host request belongs to that request instead.

    Returns ``(None, None)`` when the log has no boot transition for ``level``.
    """
    if not text or not level:
        return None, None
    boundary = len(text)
    for match in _WARP_BOUNDARY_RE.finditer(text):
        boundary = match.start()
        break
    boot = text[:boundary]
    request_id = None
    for match in _WARP_REQUEST_RE.finditer(boot):
        if match.group(1).lower() == level.lower():
            request_id = match.group(2)
    if request_id is None:
        return None, None
    for match in _WARP_READY_RE.finditer(boot):
        if match.group(2) == request_id and match.group(1).lower() == level.lower():
            return request_id, match.group(0).rstrip("\n")
    return request_id, None


def _clean(name):
    if not name:
        return ""
    base = str(name).replace("\\", "/").rsplit("/", 1)[-1]
    if len(base) > 3 and base.lower().endswith(".xw"):
        base = base[:-3]
    return base.lower()


def same_level(engine_level, requested):
    """Case-insensitive cleaned comparison. Empty names never match."""
    left = _clean(engine_level)
    right = _clean(requested)
    return bool(left) and left == right


def decode_scene_stamp(data):
    """Return the stamp fields, or None when the bytes are not a stamp."""
    if not isinstance(data, (bytes, bytearray)) or len(data) < STAMP_BYTES:
        return None
    if bytes(data[0:4]) != b"SCID" or data[4] != 1:
        return None
    name_field = bytes(data[_NAME_AT:_NAME_AT + _NAME_CAP])
    if b"\x00" not in name_field:
        return None
    level = name_field.split(b"\x00", 1)[0].decode("latin-1")

    def u32(offset):
        return int.from_bytes(data[offset:offset + 4], "little")

    def u64(offset):
        return int.from_bytes(data[offset:offset + 8], "little")

    return {
        "level": level,
        "load_refcount": u32(8),
        "request_id": u32(12),
        "post_ready_frames": u32(16),
        "guest_frame": u64(20),
        "ready": data[5],
        "valid": data[6],
    }


def read_scene_stamp(bmp):
    """Read the sidecar that sits beside a snapshot bitmap."""
    if bmp is None:
        return None
    try:
        data = Path(bmp).with_suffix(".stamp").read_bytes()
    except OSError:
        return None
    return decode_scene_stamp(data)


def text_after_scene_ready(text, ready_line):
    """The log tail after this request's scene-ready line, excluding the line."""
    if not text or not ready_line:
        return ""
    at = text.find(ready_line)
    if at < 0:
        return ""
    return text[at + len(ready_line):]


def presentation_collapsed(text):
    """True when the tail ends on a presented 0 fps sample.

    A sample at or below 0.05 sets the flag. A later sample at or above 1 fps
    clears it. Samples in between leave the flag alone, and a tail with no
    fps sample is not a collapse. Callers pass only the text after the
    scene-ready line, so a 0 fps line from boot does not count.
    """
    collapsed = False
    if not text:
        return False
    for match in _FPS_RE.finditer(text):
        raw = match.group(1) if match.group(1) is not None else match.group(2)
        try:
            sample = float(raw)
        except ValueError:
            continue
        if sample <= 0.05:
            collapsed = True
        elif sample >= 1.0:
            collapsed = False
    return collapsed


def decide_capture(collapsed, have_frame, stamp, level, mean, diff):
    """Status and whether the stamp itself proves the requested level.

    Collapse wins over a missing frame, because a dead presenter writes no
    snapshot. Picture checks run only after the stamp matches. Brightness is
    not a failure: an over-bright frame of the right level still passes.
    """
    if collapsed:
        return "presentation collapsed", False
    if not have_frame:
        return "no frame after scene ready", False
    if not stamp:
        return "provenance missing", False
    ready = stamp.get("ready") == 1 and stamp.get("valid") == 1
    if not ready or stamp.get("load_refcount") != 0:
        return "load in progress", False
    if not same_level(stamp.get("level"), level):
        return "provenance mismatch", False
    if stamp.get("post_ready_frames", 0) < 1:
        return "no post-ready frame", False
    if mean is None or mean <= 5.0:
        return "black after scene ready", True
    if diff is not None and diff < 1.5:
        return "unchanged across transition", True
    return "captured", True
