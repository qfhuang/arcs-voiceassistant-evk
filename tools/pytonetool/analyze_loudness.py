#!/usr/bin/env python3

import argparse
import json
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path


LOUDNORM_JSON_RE = re.compile(r"\{\s*\"input_i\"\s*:.*?\}", re.DOTALL)


class LoudnessAnalysisError(RuntimeError):
    pass


@dataclass
class LoudnessMetrics:
    integrated_lufs: float
    loudness_range: float
    true_peak: float


def parse_args(argv=None):
    parser = argparse.ArgumentParser(
        description="Analyze whether two audio files have similar perceived loudness using ffmpeg loudnorm."
    )
    parser.add_argument("file_a", help="First audio file")
    parser.add_argument("file_b", help="Second audio file")
    return parser.parse_args(argv)


def resolve_audio_file(path_str):
    path = Path(path_str)
    if not path.is_file():
        raise LoudnessAnalysisError(f"audio file not found: {path}")
    return path.resolve()


def summarize_ffmpeg_error(stderr_text):
    lines = [line.strip() for line in stderr_text.splitlines() if line.strip()]
    if lines:
        return lines[-1]
    return "unknown ffmpeg error"


def extract_loudnorm_json(stderr_text):
    matches = LOUDNORM_JSON_RE.findall(stderr_text)
    if not matches:
        raise LoudnessAnalysisError("failed to parse loudnorm JSON from ffmpeg output")
    return matches[-1]


def parse_metric(payload, key):
    value = payload.get(key)
    if value is None:
        raise LoudnessAnalysisError(f"ffmpeg loudnorm output missing field: {key}")

    try:
        return float(value)
    except (TypeError, ValueError) as exc:
        raise LoudnessAnalysisError(f"ffmpeg loudnorm field is not a number: {key}={value!r}") from exc


def analyze_file_loudness(audio_path):
    cmd = [
        "ffmpeg",
        "-hide_banner",
        "-nostats",
        "-i",
        str(audio_path),
        "-af",
        "loudnorm=print_format=json",
        "-f",
        "null",
        "-",
    ]

    try:
        result = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            check=False,
        )
    except FileNotFoundError as exc:
        raise LoudnessAnalysisError("ffmpeg not found; please install ffmpeg first") from exc
    except OSError as exc:
        raise LoudnessAnalysisError(f"failed to execute ffmpeg: {exc}") from exc

    if result.returncode != 0:
        raise LoudnessAnalysisError(
            f"ffmpeg failed while analyzing {audio_path.name}: {summarize_ffmpeg_error(result.stderr)}"
        )

    json_text = extract_loudnorm_json(result.stderr)

    try:
        payload = json.loads(json_text)
    except json.JSONDecodeError as exc:
        raise LoudnessAnalysisError("failed to decode loudnorm JSON output") from exc

    return LoudnessMetrics(
        integrated_lufs=parse_metric(payload, "input_i"),
        loudness_range=parse_metric(payload, "input_lra"),
        true_peak=parse_metric(payload, "input_tp"),
    )


def build_conclusion(delta_lufs):
    delta_abs = abs(delta_lufs)

    if delta_abs < 0.5:
        return f"两个文件的综合响度非常接近，听感上应当比较接近（差约 {delta_abs:.2f} LU）。"

    louder_name = "文件 B" if delta_lufs > 0 else "文件 A"
    quieter_name = "文件 A" if delta_lufs > 0 else "文件 B"

    if delta_abs < 2.0:
        return f"{louder_name} 比 {quieter_name} 略微更响，差约 {delta_abs:.2f} LU，听感上能察觉到差异。"
    if delta_abs < 5.0:
        return f"{louder_name} 比 {quieter_name} 更响，差约 {delta_abs:.2f} LU，听感差异比较明显。"
    return f"{louder_name} 明显比 {quieter_name} 更响，差约 {delta_abs:.2f} LU，响度不匹配很明显。"


def format_metrics(label, audio_path, metrics):
    return [
        f"{label}: {audio_path}",
        f"  Integrated LUFS: {metrics.integrated_lufs:.2f} LUFS",
        f"  LRA: {metrics.loudness_range:.2f} LU",
        f"  True Peak: {metrics.true_peak:.2f} dBTP",
    ]


def main(argv=None):
    args = parse_args(argv)

    try:
        file_a = resolve_audio_file(args.file_a)
        file_b = resolve_audio_file(args.file_b)

        metrics_a = analyze_file_loudness(file_a)
        metrics_b = analyze_file_loudness(file_b)
    except LoudnessAnalysisError as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1

    delta_lufs = metrics_b.integrated_lufs - metrics_a.integrated_lufs

    lines = []
    lines.extend(format_metrics("文件 A", file_a, metrics_a))
    lines.append("")
    lines.extend(format_metrics("文件 B", file_b, metrics_b))
    lines.append("")
    lines.append(f"差值 (B - A): {delta_lufs:+.2f} LU")
    lines.append(f"结论: {build_conclusion(delta_lufs)}")
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
