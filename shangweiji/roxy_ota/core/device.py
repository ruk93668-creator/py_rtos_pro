"""Device metadata structures and INFO payload decoding."""

from __future__ import annotations

import struct
from dataclasses import dataclass

from .protocol import OtaError


INFO_PAYLOAD_SIZE = 44
UINT32_MAX = 0xFFFFFFFF

_SLOT_NAMES = {0: "NONE", 1: "A", 2: "B"}
_STATE_NAMES = {
    0: "EMPTY",
    1: "DOWNLOADING",
    2: "PENDING",
    3: "CONFIRMED",
    4: "BAD",
}


@dataclass(frozen=True)
class SlotInfo:
    state: int
    version: int
    size: int
    crc32: int
    boot_attempt: int


@dataclass(frozen=True)
class DeviceInfo:
    current_slot: int
    slot_a: SlotInfo
    slot_b: SlotInfo


def parse_device_info(payload: bytes) -> DeviceInfo:
    """Decode the fixed 44-byte little-endian INFO payload."""

    # INFO 固定为 11 个 32 位字段，解包前先检查总长度。
    if len(payload) != INFO_PAYLOAD_SIZE:
        raise OtaError(
            f"INFO payload length mismatch: got {len(payload)}, "
            f"expected {INFO_PAYLOAD_SIZE}"
        )

    # 首字段标识运行槽，后两组字段分别描述 A 槽和 B 槽。
    values = struct.unpack("<11I", payload)
    return DeviceInfo(
        current_slot=values[0],
        slot_a=SlotInfo(*values[1:6]),
        slot_b=SlotInfo(*values[6:11]),
    )


def slot_name(slot: int) -> str:
    """Return a display name for current_slot, preserving unknown values."""

    # 保留未知数值，便于从设备日志定位固件版本差异。
    return _SLOT_NAMES.get(slot, f"UNKNOWN({slot})")


def state_name(state: int) -> str:
    """Return a display name for a slot state, preserving unknown values."""

    # 未识别的状态在界面上仍保留原始值。
    return _STATE_NAMES.get(state, f"UNKNOWN({state})")


def inactive_slot(current_slot: int) -> str | None:
    """Return the inactive slot, or None when the running slot is unknown."""

    # 只有设备明确运行在 A 或 B 时才能推导升级目标。
    if current_slot == 1:
        return "B"
    if current_slot == 2:
        return "A"
    return None


def next_version(slot_a_version: int, slot_b_version: int) -> int:
    """Calculate max(A, B) + 1 without uint32 wraparound."""

    # 使用两槽最高版本递增，并在达到 32 位上限时报告错误。
    maximum = max(slot_a_version, slot_b_version)
    if maximum == UINT32_MAX:
        raise OtaError("Version overflow")
    return maximum + 1
