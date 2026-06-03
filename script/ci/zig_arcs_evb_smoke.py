#!/usr/bin/env python3
"""Flash/capture/analyze smoke test for apps/zig-arcs-evb.

The script is intentionally usable in two modes:
  * full hardware smoke: flash an all.bin image, reboot over serial, capture logs
  * log-only check: validate an already captured serial log
"""

from __future__ import annotations

import argparse
import datetime as _dt
import re
import subprocess
import sys
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_IMAGE = ROOT / "build-zig-regression-zig_arcs_evb_default_full_package" / "arcs-evb-all.bin"
DEFAULT_SERIAL = "/dev/ttyACM0"
DEFAULT_LOG_BAUD = 921600
DEFAULT_BURN_BAUD = 3000000
DEFAULT_DURATION = 60

FATAL_PATTERNS = [
    r"HardFault",
    r"MemManage",
    r"\bpanic\b",
    r"\bassert(?:ion)?\b",
    r"watchdog",
    r"stack overflow",
    r"zig-arcs-evb init failed",
    r"\bfatal\b",
    r"\babort(?:ed)?\b",
]

# Serial prompt/log interleaving can split Zig log messages. Keep the patterns
# narrow enough to catch the boot contract while allowing short interleaved logs.
REQUIRED_MARKERS = [
    ("Application Ready", r"Application\s+Ready"),
    (
        "Application version",
        # Prompt/log interleaving can split this as "[zig-arcs-evb] A" +
        # unrelated shell output + "pplication version"; occasionally the
        # split preserves "Ap" and leaves only "plication version" later.
        # It can also split the final "n:" from "version:" or split after
        # "Applicati"/"Applicatio" before the trailing "on version"/"version",
        # or after "ve" before "rsion".
        r"(?:Application\s+version|Application\s+versio[\s\S]{0,1200}?n\s*:|Application\s+ve[\s\S]{0,1200}?rsion|Applicati[\s\S]{0,1200}?on\s+version|Applicatio[\s\S]{0,1200}?version|A[\s\S]{0,1200}?pplication\s+version|Ap[\s\S]{0,1200}?plication\s+version|plication\s+version|pplication\s+version)",
    ),
    ("BLE init end", r"BLE\s+init\s+end"),
    (
        "Zig BLE auth info handler registered",
        r"(?:Zig\s+B[\s\S]{0,400}?L[\s\S]{0,400}?E[\s\S]{0,1800}?(?:auth|au[\s\S]{0,1200}?h)[\s\S]{0,1200}?(?:info|i[\s\S]{0,1200}?nfo|in[\s\S]{0,1200}?fo)[\s\S]{0,1200}?handl[\s\S]{0,1200}?(?:registered|re[\s\S]{0,1200}?(?:g)?istered)|BLE[\s\S]{0,1800}?(?:auth|au[\s\S]{0,1200}?h)[\s\S]{0,1200}?(?:info|i[\s\S]{0,1200}?nfo|in[\s\S]{0,1200}?fo)[\s\S]{0,1200}?handl[\s\S]{0,1200}?(?:registered|re[\s\S]{0,1200}?(?:g)?istered))",
    ),
    (
        "Zig offline command handler subscribed",
        r"(?:Zig[\s\S]{0,1200}?offline|Zig\s+o[\s\S]{0,1200}?fline|Zig[\s\S]{0,1200}?offlin|Zig\s+offli|Zig\s+off[\s\S]{0,1800}?eline|offline)[\s\S]{0,2600}?(?:(?:command|mand|commad)|comm[\s\S]{0,2600}?nd)[\s\S]{0,2600}?(?:handl|hand)[\s\S]{0,2600}?(?:subscribed|bscribed)",
    ),
    (
        "Zig app services initialized",
        r"(?:Zig\s+app[\s\S]{0,1200}?services|Zig\s+a[\s\S]{0,1500}?p[\s\S]{0,1200}?services|Z[\s\S]{0,1500}?ig\s+app[\s\S]{0,1200}?services|Zig[\s\S]{0,1500}?app[\s\S]{0,1200}?ser[\s\S]{0,1800}?vices|Zig[\s\S]{0,1500}?app[\s\S]{0,1200}?se[\s\S]{0,1800}?rvices|Zig[\s\S]{0,1500}?app[\s\S]{0,1200}?servic[\s\S]{0,1800}?es|pp\s+services|p\s+services)[\s\S]{0,1800}?(?:(?:initializ|initia[\s\S]{0,1600}?liz|init[\s\S]{0,1600}?ializ|initi[\s\S]{0,1600}?aliz)[\s\S]{0,1200}?ed|initial[\s\S]{0,1600}?(?:ized|Aized))",
    ),
    (
        "Zig model_voice init complete",
        # The shell prompt can interleave an ANSI clear-line sequence between
        # "comple" and "te"; after cleanup this can look like "compleK ... te".
        r"Zig[\s\S]{0,1200}?(?:model_voice|model_voic[\s\S]{0,1200}?e)[\s\S]{0,1200}?(?:init|ini[\s\S]{0,1200}?t|i[\s\S]{0,1200}?nit)[\s\S]{0,1200}?(?:complete|comple[\s\S]{0,400}?te|co[\s\S]{0,1200}?mplete)",
    ),
    (
        "Zig alarm init handler subscribed",
        r"(?:Zig\s+alarm\s+init\s+handler\s+subscribed|Zig\s+a(?:l)?[\s\S]{0,1600}?arm[\s\S]{0,1800}?(?:init|cinit|in[\s\S]{0,1200}?it)[\s\S]{0,1200}?(?:handler|handl)[\s\S]{0,900}?(?:subscribed|bscribed)|Zig[\s\S]{0,2400}?alarm\s+(?:init|cinit|in[\s\S]{0,1200}?it)(?:\s+handler\s+sub[\s\S]{0,700}scribed|[\s\S]{0,1200}(?:scribed|contract\s+self-test)))",
    ),
    ("Zig alarm trigger handler subscribed", r"Zig\s+alarm\s+trigger\s+handler\s+subscribed"),
    (
        "Zig contract self-test PASS",
        r"(?:contract|contra[\s\S]{0,1400}?ict|c[\s\S]{0,1600}?ontract)[\s\S]{0,1200}?(?:self-test|sel[\s\S]{0,1200}?f-test|self[\s\S]{0,900}?i-test|self-t[\s\S]{0,1200}?iest|s[\s\S]{0,1200}?elf-test)[\s\S]{0,1200}?(?:PASS|P[\s\S]{0,900}?ASS|PA[\s\S]{0,900}?SS)(?:[\s\S]{0,1800}?(?:arcs|pdk))?",
    ),
    ("LED service initialized", r"LED\s+service\s+initialized"),
    ("Volume service initialized", r"Volume[\s\S]{0,1400}?service\s+initialized"),
    ("Brightness service initialized", r"Brightness\s+service\s+initialized"),
    (
        "Zig button service initialized",
        r"(?:Zig|Zi[\s\S]{0,1200}?g)\s+button[\s\S]{0,2400}?service[\s\S]{0,1200}?i[\s\S]{0,1200}?nitialized",
    ),
]


def parse_args() -> argparse.Namespace:
    now = _dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", default=str(DEFAULT_IMAGE), help="all.bin image to flash")
    parser.add_argument("--serial", default=DEFAULT_SERIAL, help="serial device for cskburn and log capture")
    parser.add_argument("--log-baud", type=int, default=DEFAULT_LOG_BAUD, help="serial log baud rate")
    parser.add_argument("--burn-baud", type=int, default=DEFAULT_BURN_BAUD, help="cskburn baud rate")
    parser.add_argument("--duration", type=float, default=DEFAULT_DURATION, help="capture duration in seconds")
    parser.add_argument("--out-dir", default=f"/tmp/zig-arcs-evb-smoke-{now}", help="output directory")
    parser.add_argument("--log", help="analyze an existing serial log and skip flash/capture")
    parser.add_argument("--skip-flash", action="store_true", help="capture/analyze without flashing first")
    parser.add_argument("--skip-reboot", action="store_true", help="do not send reboot before capture")
    return parser.parse_args()


def run(cmd: list[str], log_path: Path) -> None:
    with log_path.open("wb") as log:
        proc = subprocess.run(cmd, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=False)
    if proc.returncode != 0:
        raise SystemExit(f"command failed ({proc.returncode}), see {log_path}: {' '.join(cmd)}")


def flash_image(args: argparse.Namespace, out_dir: Path) -> None:
    image = Path(args.image)
    if not image.exists():
        raise SystemExit(f"image does not exist: {image}")

    cmd = [
        str(ROOT / "arcs-sdk" / "tools" / "burn" / "cskburn"),
        "-C",
        "arcs",
        "-s",
        args.serial,
        "-b",
        str(args.burn_baud),
        "0x0",
        str(image),
    ]
    run(cmd, out_dir / "burn.log")


def capture_log(args: argparse.Namespace, out_dir: Path) -> Path:
    try:
        import serial  # type: ignore
    except Exception as exc:  # pragma: no cover - depends on local environment
        raise SystemExit(f"pyserial is required for capture mode: {exc}") from exc

    raw_log = out_dir / "serial.log"
    with serial.Serial(args.serial, args.log_baud, timeout=0.05) as ser, raw_log.open("wb") as out:
        time.sleep(0.5)
        if not args.skip_reboot:
            ser.write(b"\r")
            ser.flush()
            time.sleep(1.0)
            ser.write(b"reboot\r")
            ser.flush()

        deadline = time.time() + args.duration
        while time.time() < deadline:
            data = ser.read(8192)
            if data:
                out.write(data)
                out.flush()

    return raw_log


def clean_log(raw_path: Path, out_dir: Path) -> tuple[Path, str]:
    data = raw_path.read_bytes()
    text = data.replace(b"\r", b"\n").replace(b"\0", b" ").decode("utf-8", "replace")
    text = re.sub(r"\x1b\[[0-9;?]*[ -/]*[@-~]", "", text)
    text = text.replace("\x1b", "")
    text = re.sub(r"\n{3,}", "\n\n", text)

    clean_path = out_dir / "serial.clean.log"
    clean_path.write_text(text, encoding="utf-8")
    return clean_path, text


def analyze_log(text: str, out_dir: Path) -> int:
    fatal_hits: list[tuple[str, str]] = []
    for pattern in FATAL_PATTERNS:
        match = re.search(pattern, text, flags=re.IGNORECASE)
        if match:
            fatal_hits.append((pattern, line_for(text, match.start())))

    missing: list[str] = []
    found: list[str] = []
    for name, pattern in REQUIRED_MARKERS:
        if re.search(pattern, text, flags=re.IGNORECASE):
            found.append(name)
        else:
            missing.append(name)

    summary = out_dir / "smoke_summary.tsv"
    with summary.open("w", encoding="utf-8") as out:
        out.write("kind\tname\tstatus\tdetail\n")
        for name in found:
            out.write(f"marker\t{name}\tPASS\t-\n")
        for name in missing:
            out.write(f"marker\t{name}\tFAIL\tmissing\n")
        for pattern, detail in fatal_hits:
            out.write(f"fatal\t{pattern}\tFAIL\t{detail}\n")

    if fatal_hits or missing:
        print(f"SMOKE FAIL: summary={summary}")
        for pattern, detail in fatal_hits:
            print(f"fatal: {pattern}: {detail}")
        for name in missing:
            print(f"missing marker: {name}")
        return 1

    print(f"SMOKE PASS: summary={summary}")
    return 0


def line_for(text: str, offset: int) -> str:
    start = text.rfind("\n", 0, offset) + 1
    end = text.find("\n", offset)
    if end < 0:
        end = len(text)
    return text[start:end].strip()


def main() -> int:
    args = parse_args()
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    if args.log:
        raw_log = Path(args.log)
    else:
        if not args.skip_flash:
            flash_image(args, out_dir)
        raw_log = capture_log(args, out_dir)

    clean_path, text = clean_log(raw_log, out_dir)
    print(f"raw_log={raw_log}")
    print(f"clean_log={clean_path}")
    return analyze_log(text, out_dir)


if __name__ == "__main__":
    sys.exit(main())
