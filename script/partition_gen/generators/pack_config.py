"""Render pack_config.json compatible with script/bin_packer.py."""
import json
from typing import List
from schema import Partition, PartitionTable


def _should_pack(p: Partition) -> bool:
    """True iff this partition should be included in the packed image.

    Default: any partition with `file:` set gets packed — bin_packer
    resolves the path relative to stage-dir, so "algo/algo.bin" under
    a stage-dir of apps/scanpen/res/ correctly finds the prebuilt
    resource. Set `pack: false` explicitly to exclude partitions whose
    file exists symbolically but isn't staged at build time (e.g.
    dynamically produced FS images).
    """
    if p.pack is not None:
        return bool(p.pack)
    return p.file is not None


def packable_storages(t: PartitionTable) -> List[str]:
    """Storages that have at least one packable partition, in YAML order."""
    seen = []
    for p in t.partitions:
        if _should_pack(p) and p.storage not in seen:
            seen.append(p.storage)
    return seen


def render_pack_config(t: PartitionTable, storage: str, build_dir: str = ".") -> str:
    partitions = []
    for p in t.partitions:
        if p.storage != storage:
            continue
        if not _should_pack(p):
            continue
        partitions.append({
            "file": p.file,
            "address": f"0x{p.offset:X}",
            "size": f"0x{p.size:X}",
            "desc": p.name,
        })
    data = {
        "base_dir": build_dir,
        "output": f"{t.app}-{storage}-all.bin",
        "fill": "0xFF",
        "partitions": partitions,
    }
    return json.dumps(data, indent=4, ensure_ascii=False)
