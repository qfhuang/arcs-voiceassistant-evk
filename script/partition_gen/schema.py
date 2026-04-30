"""Schema objects for the partition table spec v1.0.

Keep this module compatible with older CI images that still invoke
`python3` as Python 3.6.
"""
from typing import Dict, List, Optional


class Storage:
    def __init__(
        self,
        name: str,
        size: int,
        erase_size: int,
        burn_path: str,
        write_align: int = 4,
        driver: Optional[str] = None,
        description: Optional[str] = None,
    ) -> None:
        self.name = name
        self.size = size
        self.erase_size = erase_size
        self.burn_path = burn_path
        self.write_align = write_align
        self.driver = driver
        self.description = description
        if self.driver is None:
            self.driver = self.name


class Partition:
    def __init__(
        self,
        name: str,
        type: str,
        subtype: str,
        storage: str,
        size: int,
        offset: Optional[int] = None,
        attrs: Optional[List[str]] = None,
        format: str = "raw",
        file: Optional[str] = None,
        filesize: Optional[int] = None,
        align: Optional[int] = None,
        encrypted: bool = False,
        version: Optional[str] = None,
        checksum: str = "none",
        description: Optional[str] = None,
        xip: bool = False,
        # Include in bin_packer pack_config? None -> default True iff `file`
        # is set; set to False to exclude partitions whose file isn't
        # available at pack time (e.g. dynamically produced FS images).
        pack: Optional[bool] = None,
    ) -> None:
        self.name = name
        self.type = type
        self.subtype = subtype
        self.storage = storage
        self.size = size
        self.offset = offset
        self.attrs = list(attrs) if attrs is not None else ["rw"]
        self.format = format
        self.file = file
        self.filesize = filesize
        self.align = align
        self.encrypted = encrypted
        self.version = version
        self.checksum = checksum
        self.description = description
        self.xip = xip
        self.pack = pack


class PartitionTable:
    def __init__(
        self,
        version: str,
        app: str,
        description: Optional[str],
        storages: Dict[str, Storage],
        partitions: List[Partition],
    ) -> None:
        self.version = version
        self.app = app
        self.description = description
        self.storages = storages
        self.partitions = partitions


from pathlib import Path

try:
    import yaml
except ModuleNotFoundError:
    import miniyaml as yaml


def _to_int(v):
    if isinstance(v, int):
        return v
    if isinstance(v, str):
        s = v.strip()
        if s.lower().startswith("0x"):
            return int(s, 16)
        return int(s)
    raise TypeError(f"cannot convert to int: {v!r}")


_STORAGE_INT_FIELDS = ("size", "erase_size", "write_align")
_PARTITION_INT_FIELDS = ("size", "offset", "align", "filesize")


def _coerce_storage(name: str, raw: dict) -> Storage:
    fields = {k: v for k, v in raw.items()}
    for f in _STORAGE_INT_FIELDS:
        if f in fields and fields[f] is not None:
            fields[f] = _to_int(fields[f])
    return Storage(name=name, **fields)


def _coerce_partition(raw: dict) -> Partition:
    fields = {k: v for k, v in raw.items()}
    for f in _PARTITION_INT_FIELDS:
        if f in fields and fields[f] is not None:
            fields[f] = _to_int(fields[f])
    return Partition(**fields)


def load(path) -> PartitionTable:
    with open(path, "r", encoding="utf-8") as f:
        data = yaml.safe_load(f)
    storages = {
        name: _coerce_storage(name, raw) for name, raw in data.get("storages", {}).items()
    }
    partitions = [_coerce_partition(p) for p in data.get("partitions", [])]
    return PartitionTable(
        version=str(data.get("version", "1.0")),
        app=data["app"],
        description=data.get("description"),
        storages=storages,
        partitions=partitions,
    )


def resolve_offsets(table: PartitionTable) -> None:
    """Fill missing offsets by stacking sequentially per storage."""
    next_off = {sname: 0 for sname in table.storages}
    for p in table.partitions:
        if p.offset is None:
            p.offset = next_off[p.storage]
        next_off[p.storage] = p.offset + p.size


class FileSizeResolutionError(Exception):
    pass


def resolve_file_sizes(table: PartitionTable, stage_dir) -> None:
    """Populate missing partition filesizes from files under stage_dir."""
    if stage_dir is None:
        return

    stage_root = Path(stage_dir)
    for p in table.partitions:
        if p.file is None or p.filesize is not None:
            continue

        file_path = stage_root / p.file
        if not file_path.is_file():
            raise FileSizeResolutionError(
                f"{p.name}: file not found for filesize resolution: {file_path}"
            )
        p.filesize = file_path.stat().st_size
