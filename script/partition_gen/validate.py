"""Validation rules for the partition table spec v1.0."""
from typing import List
from schema import PartitionTable


class ValidationError(Exception):
    pass


TYPE_SUBTYPES = {
    "bootloader": {"boot"},
    "firmware":   {"cp", "ap"},
    "resource":   {"algo", "tone", "font", "ui_assets", "romfs"},
    "factory":    {"mac", "sn", "calib", "license", "key"},
    "metadata":   {"ota_data", "boot_flag", "part_table"},
    "data":       {"settings", "userdata", "diagnostic"},
}

VALID_FORMATS = {"raw", "fat32", "littlefs", "romfs", "nvs", "fcb"}
FORMAT_ALLOWED_TYPES = {"data", "resource"}  # format != raw only here

TYPE_FORBIDDEN_ATTRS = {
    "bootloader": {"ota"},
    "factory":    {"ota"},
    "metadata":   {"ota"},
}

PAIRED_SUBTYPES = {"ota_data", "boot_flag"}


def _check_name_uniqueness(t: PartitionTable, errors: List[str]):
    seen = set()
    for p in t.partitions:
        if p.name in seen:
            errors.append(f"duplicate name: {p.name}")
        seen.add(p.name)


def _check_storage_reference(t: PartitionTable, errors: List[str]):
    for p in t.partitions:
        if p.storage not in t.storages:
            errors.append(f"{p.name}: unknown storage {p.storage!r}")


def _check_alignment_and_bounds(t: PartitionTable, errors: List[str]):
    for p in t.partitions:
        s = t.storages.get(p.storage)
        if s is None:
            continue  # reported elsewhere
        if p.offset % s.erase_size != 0:
            errors.append(
                f"{p.name}: offset 0x{p.offset:x} not aligned to erase_size 0x{s.erase_size:x}"
            )
        if p.size % s.erase_size != 0:
            errors.append(
                f"{p.name}: size 0x{p.size:x} not aligned to erase_size 0x{s.erase_size:x}"
            )
        if p.offset + p.size > s.size:
            errors.append(
                f"{p.name}: exceeds storage bounds "
                f"(end 0x{p.offset + p.size:x} > size 0x{s.size:x})"
            )


def _check_overlap(t: PartitionTable, errors: List[str]):
    per_storage = {}
    for p in t.partitions:
        per_storage.setdefault(p.storage, []).append(p)
    for sname, parts in per_storage.items():
        sorted_parts = sorted(parts, key=lambda p: p.offset)
        for i in range(1, len(sorted_parts)):
            prev = sorted_parts[i - 1]
            cur = sorted_parts[i]
            if prev.offset + prev.size > cur.offset:
                errors.append(
                    f"overlap in {sname}: {prev.name} "
                    f"(0x{prev.offset:x}+0x{prev.size:x}) vs {cur.name} "
                    f"(0x{cur.offset:x})"
                )


def _check_type_subtype(t: PartitionTable, errors: List[str]):
    for p in t.partitions:
        if p.type not in TYPE_SUBTYPES:
            errors.append(f"{p.name}: unknown type {p.type!r}")
            continue
        if p.subtype not in TYPE_SUBTYPES[p.type]:
            errors.append(
                f"{p.name}: subtype {p.subtype!r} not allowed for type {p.type!r}"
            )


def _check_format(t: PartitionTable, errors: List[str]):
    for p in t.partitions:
        if p.format not in VALID_FORMATS:
            errors.append(f"{p.name}: unknown format {p.format!r}")
            continue
        if p.format != "raw" and p.type not in FORMAT_ALLOWED_TYPES:
            errors.append(
                f"{p.name}: format {p.format!r} not allowed on type {p.type!r}"
            )


def _check_bootloader_position(t: PartitionTable, errors: List[str]):
    for p in t.partitions:
        if p.type == "bootloader" and p.offset != 0:
            errors.append(f"{p.name}: bootloader must be at offset 0")


def _check_type_forbidden_attrs(t: PartitionTable, errors: List[str]):
    for p in t.partitions:
        forbidden = TYPE_FORBIDDEN_ATTRS.get(p.type, set())
        for a in p.attrs:
            if a in forbidden:
                errors.append(
                    f"{p.name}: attr {a!r} forbidden on type {p.type!r}"
                )


def _check_encryption(t: PartitionTable, errors: List[str]):
    for p in t.partitions:
        if p.encrypted and p.type == "metadata":
            errors.append(
                f"{p.name}: metadata partitions cannot be encrypted"
            )


def _check_filesize(t: PartitionTable, errors: List[str]):
    for p in t.partitions:
        if p.filesize is None:
            continue
        if p.file is None:
            errors.append(f"{p.name}: filesize requires a file")
            continue
        if p.filesize <= 0:
            errors.append(f"{p.name}: filesize must be > 0")
            continue
        if p.filesize > p.size:
            errors.append(
                f"{p.name}: filesize 0x{p.filesize:x} exceeds partition size 0x{p.size:x}"
            )


def _check_paired_subtypes(t: PartitionTable, errors: List[str]):
    for paired in PAIRED_SUBTYPES:
        parts = [p for p in t.partitions if p.subtype == paired]
        if len(parts) == 0:
            continue
        if len(parts) != 2:
            errors.append(
                f"subtype {paired!r} must appear as a pair; found {len(parts)}"
            )
            continue
        if parts[0].size != parts[1].size:
            errors.append(
                f"subtype {paired!r} pair size mismatch: "
                f"{parts[0].name}=0x{parts[0].size:x} vs "
                f"{parts[1].name}=0x{parts[1].size:x}"
            )


def _check_ab_slots(t: PartitionTable, errors: List[str]):
    for p in t.partitions:
        has_a = "slot_a" in p.attrs
        has_b = "slot_b" in p.attrs
        has_ota = "ota" in p.attrs
        if (has_a or has_b) and not has_ota:
            errors.append(f"{p.name}: slot_a/slot_b requires 'ota' attr")

    # pair check
    slot_a = [p for p in t.partitions if "slot_a" in p.attrs]
    slot_b = [p for p in t.partitions if "slot_b" in p.attrs]
    a_by_sub = {p.subtype: p for p in slot_a}
    b_by_sub = {p.subtype: p for p in slot_b}
    for sub, pa in a_by_sub.items():
        pb = b_by_sub.get(sub)
        if pb is None:
            errors.append(f"{pa.name}: slot_a without matching slot_b for subtype {sub}")
            continue
        if pa.size != pb.size:
            errors.append(
                f"{pa.name}/{pb.name}: A/B size mismatch "
                f"(0x{pa.size:x} vs 0x{pb.size:x})"
            )
    for sub, pb in b_by_sub.items():
        if sub not in a_by_sub:
            errors.append(f"{pb.name}: slot_b without matching slot_a for subtype {sub}")


def validate(t: PartitionTable) -> None:
    errors: List[str] = []
    _check_name_uniqueness(t, errors)
    _check_storage_reference(t, errors)
    _check_type_subtype(t, errors)
    _check_format(t, errors)
    _check_bootloader_position(t, errors)
    _check_type_forbidden_attrs(t, errors)
    _check_encryption(t, errors)
    _check_filesize(t, errors)
    _check_paired_subtypes(t, errors)
    _check_ab_slots(t, errors)
    _check_alignment_and_bounds(t, errors)
    _check_overlap(t, errors)
    if errors:
        raise ValidationError("; ".join(errors))
