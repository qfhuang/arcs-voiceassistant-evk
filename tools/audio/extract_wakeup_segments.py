#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# 执行指令：python extract_wakeup_segments.py -i output_06111445_fan_on.pcm --seconds 3

"""
从 serial_capture.py 录制的纯 PCM 文件中查找 CDC 唤醒标记帧，并提取标记前后音频。
多个唤醒片段会按出现顺序拼接保存到同一个输出文件，标记帧不写入输出。

默认匹配当前固件的标记格式：
  - 16 kHz / 16-bit little-endian / 6 路交错 PCM
  - 32 ms 标记帧
  - 标记帧中间 1/2 时长所有通道写入 30000，其余为 0
"""

import argparse
import contextlib
import mmap
import struct
import sys
import wave
from pathlib import Path


DEFAULT_SAMPLE_RATE = 16000
DEFAULT_CHANNELS = 6
DEFAULT_BIT_DEPTH = 16
DEFAULT_CONTEXT_SECONDS = 3.0
DEFAULT_MARKER_DURATION_MS = 32.0
DEFAULT_MARKER_VALUE = 30000


def non_negative_float(text):
    value = float(text)
    if value < 0:
        raise argparse.ArgumentTypeError("必须是非负数")
    return value


def positive_float(text):
    value = float(text)
    if value <= 0:
        raise argparse.ArgumentTypeError("必须大于 0")
    return value


def positive_int(text):
    value = int(text, 0)
    if value <= 0:
        raise argparse.ArgumentTypeError("必须大于 0")
    return value


def marker_value_int16(text):
    value = int(text, 0)
    if value < -32768 or value > 0xffff:
        raise argparse.ArgumentTypeError("必须在 int16 或 uint16 原始值范围内")
    return value


def pack_int16_raw(value):
    if value < 0:
        return struct.pack("<h", value)
    return struct.pack("<H", value & 0xffff)


def format_seconds(seconds):
    text = f"{seconds:.3f}".rstrip("0").rstrip(".")
    return text or "0"


def build_marker_patterns(sample_rate, channels, sample_width,
                          marker_duration_ms, marker_value):
    if sample_width != 2:
        raise ValueError("当前仅支持 16-bit PCM")

    marker_frames = int(sample_rate * marker_duration_ms / 1000.0)
    if marker_frames <= 0:
        raise ValueError("标记帧采样点数为 0，请检查采样率和标记时长")

    pulse_start = marker_frames // 4
    pulse_end = marker_frames * 3 // 4
    pulse_frames = pulse_end - pulse_start
    if pulse_frames <= 0:
        raise ValueError("标记脉冲采样点数为 0，请检查标记时长")

    zero_frame = b"\x00" * (channels * sample_width)
    pulse_sample = pack_int16_raw(marker_value)
    pulse_frame = pulse_sample * channels
    full_pattern = (
        zero_frame * pulse_start +
        pulse_frame * pulse_frames +
        zero_frame * (marker_frames - pulse_end)
    )
    pulse_pattern = pulse_frame * pulse_frames

    return {
        "full": full_pattern,
        "pulse": pulse_pattern,
        "marker_frames": marker_frames,
        "pulse_start": pulse_start,
        "pulse_frames": pulse_frames,
    }


def find_marker_starts(mm, pattern, frame_size, marker_offset_frames=0):
    marker_starts = []
    search_pos = 0

    while True:
        found = mm.find(pattern, search_pos)
        if found < 0:
            break

        if found % frame_size != 0:
            search_pos = found + 1
            continue

        marker_start = found // frame_size - marker_offset_frames
        if marker_start >= 0:
            marker_starts.append(marker_start)

        search_pos = found + max(len(pattern), frame_size)

    return marker_starts


def make_output_paths(output_dir, prefix, suffix, channels, split_channels):
    main_path = output_dir / f"{prefix}_wakeup_segments{suffix}"
    paths = [main_path]
    if split_channels:
        paths.extend(
            main_path.with_name(f"{main_path.stem}_ch{channel}{suffix}")
            for channel in range(channels)
        )
    return paths


def check_output_paths(paths, allow_overwrite):
    if allow_overwrite:
        return

    for path in paths:
        if path.exists():
            raise FileExistsError(f"{path} 已存在，使用 --allow-overwrite 允许覆盖")


def deinterleave_channel(data, channel, channels, sample_width):
    frame_size = channels * sample_width
    frame_count = len(data) // frame_size
    out = bytearray(frame_count * sample_width)
    view = memoryview(data)

    src_offset = channel * sample_width
    for frame in range(frame_count):
        src_start = frame * frame_size + src_offset
        dst_start = frame * sample_width
        out[dst_start:dst_start + sample_width] = view[src_start:src_start + sample_width]

    return bytes(out)


def remove_marker_frames(segment, segment_start_frame, segment_end_frame,
                         marker_starts, marker_frames, frame_size):
    ranges = []
    for marker_start_frame in marker_starts:
        marker_end_frame = marker_start_frame + marker_frames
        if marker_start_frame < segment_end_frame and marker_end_frame > segment_start_frame:
            start = max(marker_start_frame, segment_start_frame)
            end = min(marker_end_frame, segment_end_frame)
            ranges.append((
                (start - segment_start_frame) * frame_size,
                (end - segment_start_frame) * frame_size,
            ))

    if not ranges:
        return segment

    cleaned = bytearray(segment)
    for start_byte, end_byte in reversed(ranges):
        del cleaned[start_byte:end_byte]
    return bytes(cleaned)


def open_output_writer(path, output_format, channels, sample_width, sample_rate):
    if output_format == "wav":
        writer = wave.open(str(path), "wb")
        writer.setnchannels(channels)
        writer.setsampwidth(sample_width)
        writer.setframerate(sample_rate)
        return writer

    return open(path, "wb")


def write_output(writer, output_format, data):
    if output_format == "wav":
        writer.writeframes(data)
    else:
        writer.write(data)


def write_segment_to_outputs(segment, main_writer, channel_writers, output_format,
                             channels, sample_width):
    write_output(main_writer, output_format, segment)

    for channel, writer in enumerate(channel_writers):
        channel_data = deinterleave_channel(segment, channel, channels, sample_width)
        write_output(writer, output_format, channel_data)


def parse_args():
    parser = argparse.ArgumentParser(
        description="提取 serial_capture.py 录制 PCM 中唤醒标记前后的音频片段",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=f"""
示例:
  %(prog)s -i test.pcm
  %(prog)s -i test.pcm --seconds 5
  %(prog)s -i test.pcm --format wav --split-channels

默认音频格式:
  {DEFAULT_SAMPLE_RATE} Hz / {DEFAULT_BIT_DEPTH}-bit / {DEFAULT_CHANNELS}ch interleaved PCM
""",
    )

    parser.add_argument(
        "-i", "--input",
        required=True,
        help="serial_capture.py 录制出的 PCM 文件",
    )
    parser.add_argument(
        "-o", "--output-dir",
        default=None,
        help="输出目录，默认: 输入文件所在目录",
    )
    parser.add_argument(
        "--prefix",
        default=None,
        help="输出文件名前缀，默认使用输入文件名",
    )
    parser.add_argument(
        "-s", "--seconds",
        type=non_negative_float,
        default=DEFAULT_CONTEXT_SECONDS,
        help=f"提取标记前后各多少秒，默认: {format_seconds(DEFAULT_CONTEXT_SECONDS)}",
    )
    parser.add_argument(
        "--sample-rate",
        type=positive_int,
        default=DEFAULT_SAMPLE_RATE,
        help=f"采样率，默认: {DEFAULT_SAMPLE_RATE}",
    )
    parser.add_argument(
        "--channels",
        type=positive_int,
        default=DEFAULT_CHANNELS,
        help=f"通道数，默认: {DEFAULT_CHANNELS}",
    )
    parser.add_argument(
        "--bit-depth",
        type=int,
        choices=(16,),
        default=DEFAULT_BIT_DEPTH,
        help=f"位深，默认: {DEFAULT_BIT_DEPTH}",
    )
    parser.add_argument(
        "--marker-duration-ms",
        type=positive_float,
        default=DEFAULT_MARKER_DURATION_MS,
        help=f"标记帧时长，默认: {format_seconds(DEFAULT_MARKER_DURATION_MS)} ms",
    )
    parser.add_argument(
        "--marker-value",
        type=marker_value_int16,
        default=DEFAULT_MARKER_VALUE,
        help=f"标记脉冲采样值，默认: {DEFAULT_MARKER_VALUE}",
    )
    parser.add_argument(
        "--pulse-only",
        action="store_true",
        help="只匹配标记中间的脉冲区，不要求前后静音区完全匹配",
    )
    parser.add_argument("--strip-marker", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument(
        "--format",
        choices=("pcm", "wav"),
        default="pcm",
        help="输出格式，默认: pcm",
    )
    parser.add_argument(
        "--split-channels",
        action="store_true",
        help="除多通道汇总文件外，额外输出每路单通道汇总文件",
    )
    parser.add_argument(
        "--allow-overwrite",
        action="store_true",
        help="允许覆盖已存在的输出文件",
    )
    parser.add_argument(
        "--verbose",
        action="store_true",
        help="打印每个唤醒片段的详细信息",
    )

    return parser.parse_args()


def main():
    args = parse_args()

    input_path = Path(args.input)
    if not input_path.exists():
        print(f"[错误] 输入文件不存在: {input_path}", file=sys.stderr)
        return 1

    sample_width = args.bit_depth // 8
    frame_size = args.channels * sample_width
    if frame_size <= 0:
        print("[错误] PCM 帧大小非法", file=sys.stderr)
        return 1

    output_dir = Path(args.output_dir) if args.output_dir else input_path.parent
    output_dir.mkdir(parents=True, exist_ok=True)
    prefix = args.prefix or input_path.stem
    suffix = ".wav" if args.format == "wav" else ".pcm"
    output_paths = make_output_paths(
        output_dir,
        prefix,
        suffix,
        args.channels,
        args.split_channels,
    )
    try:
        check_output_paths(output_paths, args.allow_overwrite)
    except FileExistsError as exc:
        print(f"[错误] {exc}", file=sys.stderr)
        return 1

    try:
        patterns = build_marker_patterns(
            args.sample_rate,
            args.channels,
            sample_width,
            args.marker_duration_ms,
            args.marker_value,
        )
    except ValueError as exc:
        print(f"[错误] {exc}", file=sys.stderr)
        return 1

    file_size = input_path.stat().st_size
    if file_size == 0:
        print("[错误] 输入文件为空", file=sys.stderr)
        return 1

    if file_size % frame_size != 0:
        valid_size = (file_size // frame_size) * frame_size
        print(
            f"[警告] 文件大小 {file_size} 未按 {args.channels}ch/{args.bit_depth}bit 对齐，"
            f"尾部 {file_size - valid_size} 字节将忽略"
        )
    else:
        valid_size = file_size

    total_frames = valid_size // frame_size
    context_frames = int(round(args.seconds * args.sample_rate))
    marker_frames = patterns["marker_frames"]

    with open(input_path, "rb") as in_file:
        with mmap.mmap(in_file.fileno(), 0, access=mmap.ACCESS_READ) as mm:
            if args.pulse_only:
                marker_starts = find_marker_starts(
                    mm,
                    patterns["pulse"],
                    frame_size,
                    marker_offset_frames=patterns["pulse_start"],
                )
            else:
                marker_starts = find_marker_starts(
                    mm,
                    patterns["full"],
                    frame_size,
                    marker_offset_frames=0,
                )

            if not marker_starts:
                print("[提示] 未找到唤醒标记帧")
                return 0

            written_frames = 0

            with contextlib.ExitStack() as stack:
                main_writer = stack.enter_context(open_output_writer(
                    output_paths[0],
                    args.format,
                    args.channels,
                    sample_width,
                    args.sample_rate,
                ))
                channel_writers = [
                    stack.enter_context(open_output_writer(
                        path,
                        args.format,
                        1,
                        sample_width,
                        args.sample_rate,
                    ))
                    for path in output_paths[1:]
                ]

                for event_index, marker_start_frame in enumerate(marker_starts, start=1):
                    marker_end_frame = marker_start_frame + marker_frames
                    segment_start = max(0, marker_start_frame - context_frames)
                    segment_end = min(total_frames, marker_end_frame + context_frames)
                    start_byte = segment_start * frame_size
                    end_byte = segment_end * frame_size
                    segment = bytes(mm[start_byte:end_byte])
                    segment = remove_marker_frames(
                        segment,
                        segment_start,
                        segment_end,
                        marker_starts,
                        marker_frames,
                        frame_size,
                    )

                    write_segment_to_outputs(
                        segment,
                        main_writer,
                        channel_writers,
                        args.format,
                        args.channels,
                        sample_width,
                    )
                    written_frames += len(segment) // frame_size

                    marker_time_s = marker_start_frame / args.sample_rate
                    actual_pre_s = (marker_start_frame - segment_start) / args.sample_rate
                    actual_post_s = max(0, segment_end - marker_end_frame) / args.sample_rate
                    if args.verbose:
                        marker_time_s = marker_start_frame / args.sample_rate
                        actual_pre_s = (marker_start_frame - segment_start) / args.sample_rate
                        actual_post_s = max(0, segment_end - marker_end_frame) / args.sample_rate
                        print(
                            f"  #{event_index}: t={marker_time_s:.3f}s, "
                            f"前{actual_pre_s:.3f}s/后{actual_post_s:.3f}s -> 已追加，标记帧已删除"
                        )

    written_seconds = written_frames / args.sample_rate
    print(f"完成: 找到 {len(marker_starts)} 个唤醒标记，汇总音频时长约 {written_seconds:.3f}s")
    print("输出文件:")
    for path in output_paths:
        print(f"  {path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
