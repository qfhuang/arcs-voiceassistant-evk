"""Render partitions_report.txt — human-readable layout + gaps."""
from schema import PartitionTable


def render_report(t: PartitionTable) -> str:
    lines = [f"Partition table: {t.app} (schema {t.version})"]
    if t.description:
        lines.append(t.description)
    lines.append("")

    for sname, s in t.storages.items():
        lines.append(f"Storage: {sname}  size=0x{s.size:X}  erase=0x{s.erase_size:X}  burn={s.burn_path}")
        lines.append("  " + "-" * 72)
        lines.append(f"  {'offset':<12}{'end':<12}{'size':<12}{'name':<16}{'type/subtype':<20}")
        lines.append("  " + "-" * 72)
        parts = sorted(
            [p for p in t.partitions if p.storage == sname],
            key=lambda p: p.offset,
        )
        prev_end = 0
        for p in parts:
            if p.offset > prev_end:
                gap = p.offset - prev_end
                lines.append(
                    f"  0x{prev_end:06X}  0x{p.offset:06X}  0x{gap:06X}  <gap>"
                )
            lines.append(
                f"  0x{p.offset:06X}  0x{p.offset+p.size:06X}  0x{p.size:06X}  "
                f"{p.name:<16}{p.type}/{p.subtype}"
            )
            prev_end = p.offset + p.size
        if prev_end < s.size:
            gap = s.size - prev_end
            lines.append(
                f"  0x{prev_end:06X}  0x{s.size:06X}  0x{gap:06X}  <gap>"
            )
        lines.append("")
    return "\n".join(lines)
