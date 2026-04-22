#!/usr/bin/env python3
"""
Tone Tool - TTS synthesis and pack/unpack audio files to/from tone.bin

Binary format:
+------------------+
| total_cnt (2B)   |  uint16_t, total number of audio files
+------------------+
| len[0] (4B)      |  uint32_t, length of audio file 0
| len[1] (4B)      |
| ...              |
| len[n-1] (4B)    |  total_cnt lengths
+------------------+
| audio_data[0]    |  raw audio data 0
| audio_data[1]    |
| ...              |
| audio_data[n-1]  |
+------------------+

Config file format:
  YAML (.yaml/.yml):
    # Single language mode:
    tts:
      vcn: x2_chongchong
      speed: 50
      volume: 50
    tones:
      - text: "hello"
      - file: "audio.mp3"
      - empty: true

    # Multi-language mode:
    languages: [zh, en, pt]
    tts:
      zh:
        vcn: x2_chongchong
        speed: 50
        volume: 50
      en:
        vcn: x2_english
        speed: 50
        volume: 50
    tones:
      - id: TONE_HELLO
        desc: greeting
        zh: { text: "你好" }
        en: { text: "Hello" }
        pt: { text: "Olá" }
      - id: TONE_BEEP
        file: beep.mp3  # shared across all languages

  Text (.txt):
    text content to synthesize
    @file.mp3  (use existing audio file)
    -  (empty slot)
"""

import argparse
import http.client
import json
import os
import struct
import urllib.request
from pathlib import Path

try:
    import yaml
    HAS_YAML = True
except ImportError:
    HAS_YAML = False


def parse_int_arg(value):
    """Parse decimal or 0x-prefixed integer arguments."""
    return int(value, 0)


def format_hex_dec(value):
    """Format an integer as both hex and decimal."""
    return f"0x{value:X} ({value})"


def parse_args():
    parser = argparse.ArgumentParser(description="Tone Tool - TTS + Pack/Unpack")
    subparsers = parser.add_subparsers(dest="command", required=True)

    # Build subcommand (TTS + Pack)
    build_parser = subparsers.add_parser("build", help="Build tone.bin from config (TTS + Pack)")
    build_parser.add_argument("--config", "-c", required=True, help="Config file path (.yaml or .txt)")
    build_parser.add_argument(
        "--output",
        "-o",
        default="tone.bin",
        help="Output file path (default: tone.bin). For multi-lang, use {lang} placeholder e.g. tone_{lang}.bin",
    )
    build_parser.add_argument("--header", "-H", help="Output header file path (e.g., tone.h)")
    build_parser.add_argument("--token", "-t", required=True, help="TTS API token")
    build_parser.add_argument("--vcn", default=None, help="Voice name (override config)")
    build_parser.add_argument("--speed", type=int, default=None, help="Speech speed 0-100 (override config)")
    build_parser.add_argument("--volume", type=int, default=None, help="Volume 0-100 (override config)")
    build_parser.add_argument("--cache", help="Cache directory for TTS audio (skip if cached)")
    build_parser.add_argument("--save-audio", "-s", help="Save audio files to directory")
    build_parser.add_argument("--lang", "-l", help="Build specific language only (for multi-lang config)")

    # Pack subcommand (legacy)
    pack_parser = subparsers.add_parser("pack", help="Pack audio files into tone.bin")
    pack_parser.add_argument(
        "--input", "-i", required=True, help="Input directory (auto mode) or config file (config mode)"
    )
    pack_parser.add_argument("--output", "-o", default="tone.bin", help="Output file path (default: tone.bin)")
    pack_parser.add_argument("--ext", "-e", default=".mp3", help="Audio file extension filter (default: .mp3)")

    # Unpack subcommand
    unpack_parser = subparsers.add_parser("unpack", help="Unpack tone.bin into audio files")
    unpack_parser.add_argument("--input", "-i", required=True, help="Input tone.bin file path")
    unpack_parser.add_argument("--output", "-o", default=".", help="Output directory (default: current directory)")
    unpack_parser.add_argument("--ext", "-e", default=".mp3", help="Output file extension (default: .mp3)")
    unpack_parser.add_argument("--config", "-c", help="Generate config file for rebuilding")

    # Locate subcommand
    locate_parser = subparsers.add_parser("locate", help="Locate which tone entry contains the given address")
    locate_parser.add_argument("--input", "-i", required=True, help="Input tone.bin file path")
    locate_parser.add_argument(
        "--base", required=True, type=parse_int_arg, help="Base address of tone.bin in memory/flash"
    )
    locate_parser.add_argument(
        "--addr", required=True, type=parse_int_arg, help="Target address to locate inside tone.bin"
    )

    # Header subcommand
    header_parser = subparsers.add_parser(
        "header", help="Generate legacy tone.h from a tts.txt-style text list"
    )
    header_parser.add_argument("--texts", required=True, help="Input text file path (e.g. tts.txt)")
    header_parser.add_argument("--output", "-o", required=True, help="Output tone.h file path")
    header_parser.add_argument(
        "--tone-bin",
        help="Optional tone.bin file path used only to validate entry count matches the text list",
    )

    return parser.parse_args()


# ============ TTS Functions ============


def tts_request(token, text, vcn, speed, volume):
    """Make a single TTS request and return parsed JSON"""
    conn = http.client.HTTPSConnection("api.listenai.com")
    payload = json.dumps(
        {
            "vcn": vcn,
            "speed": speed,
            "volume": volume,
            "text": text,
        }
    )

    headers = {
        "Authorization": f"Bearer {token}",
        "Content-Type": "application/json",
    }

    conn.request("POST", "/v1/tts", payload, headers)
    res = conn.getresponse()
    data = res.read()
    return json.loads(data.decode("utf-8"))


def download_audio(url):
    """Download audio and return bytes"""
    with urllib.request.urlopen(url) as response:
        return response.read()


def tts_synthesize(token, text, vcn, speed, volume):
    """Synthesize text to audio bytes"""
    result = tts_request(token, text, vcn, speed, volume)
    url = result.get("secure_url") or result.get("url")
    if url:
        return download_audio(url)
    raise Exception(f"TTS failed: {result}")


# ============ Config Parsing ============


def is_multi_lang_config(config):
    """Check if config is multi-language format"""
    return "languages" in config and isinstance(config["languages"], list)


def parse_yaml_config_multi_lang(config_path):
    """Parse multi-language YAML config file

    Returns:
        languages: list of language codes
        tts_settings: dict of {lang: {vcn, speed, volume}}
        entries: list of (id, desc, {lang: (type, content)})
    """
    if not HAS_YAML:
        raise ImportError("PyYAML is required for YAML config. Install with: pip install pyyaml")

    config_file = Path(config_path)
    if not config_file.exists():
        raise FileNotFoundError(f"Config file not found: {config_path}")

    base_dir = config_file.parent

    with open(config_path, "r", encoding="utf-8") as f:
        config = yaml.safe_load(f)

    languages = config.get("languages", [])
    if not languages:
        raise ValueError("Multi-lang config must have 'languages' list")

    # Parse TTS settings per language
    tts_settings = {}
    tts_config = config.get("tts", {})
    default_tts = {"vcn": "x2_chongchong", "speed": 50, "volume": 50}

    for lang in languages:
        if lang in tts_config and isinstance(tts_config[lang], dict):
            tts_settings[lang] = {**default_tts, **tts_config[lang]}
        else:
            tts_settings[lang] = default_tts.copy()

    # Parse tones with multi-lang support
    # entries: list of (id, desc, {lang: (type, content)})
    entries = []
    tones = config.get("tones", [])

    for item in tones:
        if item is None:
            # Empty for all languages
            lang_entries = {lang: ("empty", "") for lang in languages}
            entries.append(("", "", lang_entries))
        elif isinstance(item, dict):
            desc = item.get("desc", "")
            tone_id = item.get("id", "")

            # Check for shared file (applies to all languages)
            if "file" in item:
                file_path = base_dir / item["file"]
                lang_entries = {lang: ("file", file_path) for lang in languages}
                entries.append((tone_id, desc, lang_entries))
                continue

            # Check for shared empty
            if "empty" in item:
                lang_entries = {lang: ("empty", "") for lang in languages}
                entries.append((tone_id, desc, lang_entries))
                continue

            # Parse per-language entries
            lang_entries = {}
            for lang in languages:
                if lang in item and isinstance(item[lang], dict):
                    lang_item = item[lang]
                    if "text" in lang_item:
                        lang_entries[lang] = ("text", lang_item["text"])
                    elif "file" in lang_item:
                        file_path = base_dir / lang_item["file"]
                        lang_entries[lang] = ("file", file_path)
                    elif "empty" in lang_item:
                        lang_entries[lang] = ("empty", "")
                    else:
                        lang_entries[lang] = ("empty", "")
                else:
                    # Language not specified, use empty
                    lang_entries[lang] = ("empty", "")

            entries.append((tone_id, desc, lang_entries))
        else:
            # Treat as text for all languages (not recommended for multi-lang)
            lang_entries = {lang: ("text", str(item)) for lang in languages}
            entries.append(("", "", lang_entries))

    return languages, tts_settings, entries


def parse_yaml_config(config_path):
    """Parse YAML config file

    Returns:
        tts_settings: dict with vcn, speed, volume
        entries: list of (type, content) tuples
    """
    if not HAS_YAML:
        raise ImportError("PyYAML is required for YAML config. Install with: pip install pyyaml")

    config_file = Path(config_path)
    if not config_file.exists():
        raise FileNotFoundError(f"Config file not found: {config_path}")

    base_dir = config_file.parent

    with open(config_path, "r", encoding="utf-8") as f:
        config = yaml.safe_load(f)

    # Check if multi-language config
    if is_multi_lang_config(config):
        return None  # Signal to use multi-lang parser

    # Parse TTS settings
    tts_settings = {
        "vcn": "x2_chongchong",
        "speed": 50,
        "volume": 50,
    }
    if "tts" in config and config["tts"]:
        tts_settings.update(config["tts"])

    # Parse tones
    # entries: list of (type, content, desc, id)
    entries = []
    tones = config.get("tones", [])
    for item in tones:
        if item is None:
            entries.append(("empty", "", "", ""))
        elif isinstance(item, dict):
            desc = item.get("desc", "")
            tone_id = item.get("id", "")
            if "text" in item:
                entries.append(("text", item["text"], desc, tone_id))
            elif "file" in item:
                file_path = base_dir / item["file"]
                entries.append(("file", file_path, desc, tone_id))
            elif "empty" in item:
                entries.append(("empty", "", desc, tone_id))
            else:
                entries.append(("empty", "", desc, tone_id))
        else:
            # Treat as text
            entries.append(("text", str(item), "", ""))

    return tts_settings, entries


def parse_text_config(config_path):
    """Parse text config file

    Returns:
        tts_settings: None (use defaults)
        entries: list of (type, content) tuples
    """
    config_file = Path(config_path)
    if not config_file.exists():
        raise FileNotFoundError(f"Config file not found: {config_path}")

    base_dir = config_file.parent
    entries = []

    with open(config_path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            # Skip empty lines and comments
            if not line or line.startswith("#"):
                continue

            if line == "-":
                entries.append(("empty", "", "", ""))
            elif line.startswith("@"):
                file_name = line[1:].strip()
                file_path = base_dir / file_name
                entries.append(("file", file_path, "", ""))
            else:
                entries.append(("text", line, "", ""))

    return None, entries


def parse_header_texts(text_path):
    """Parse a tts.txt-style file into a plain text list for legacy header generation."""
    input_file = Path(text_path)
    if not input_file.exists():
        raise FileNotFoundError(f"Text file not found: {text_path}")

    texts = []
    with open(text_path, "r", encoding="utf-8") as f:
        for line in f:
            text = line.strip()
            if not text or text.startswith("#"):
                continue
            texts.append(text)

    if not texts:
        raise ValueError(f"No text entries found in: {text_path}")

    return texts


def parse_build_config(config_path):
    """Parse build config file (auto-detect format)

    Returns:
        For single-lang: (tts_settings, entries)
        For multi-lang: None (use parse_build_config_multi_lang instead)
    """
    config_file = Path(config_path)
    suffix = config_file.suffix.lower()

    if suffix in (".yaml", ".yml"):
        return parse_yaml_config(config_path)
    return parse_text_config(config_path)


def is_multi_lang_yaml(config_path):
    """Check if YAML config is multi-language format"""
    if not HAS_YAML:
        return False

    config_file = Path(config_path)
    if not config_file.exists() or config_file.suffix.lower() not in (".yaml", ".yml"):
        return False

    with open(config_path, "r", encoding="utf-8") as f:
        config = yaml.safe_load(f)

    return is_multi_lang_config(config)


def parse_legacy_config(config_path):
    """Parse legacy config file (filename,description format)"""
    config_file = Path(config_path)
    if not config_file.exists():
        raise FileNotFoundError(f"Config file not found: {config_path}")

    base_dir = config_file.parent
    entries = []

    with open(config_path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue

            parts = line.split(",", 1)
            file_name = parts[0].strip()
            desc = parts[1].strip() if len(parts) > 1 else ""

            if file_name:
                file_path = base_dir / file_name
                entries.append((file_path, desc))
            else:
                entries.append((None, desc))

    return entries


# ============ Build (TTS + Pack) ============


def validate_entries(entries):
    """Validate entries for duplicate IDs

    Returns:
        True if valid, False if duplicate IDs found
    """
    id_map = {}  # id -> index
    has_error = False

    for i, (entry_type, content, desc, tone_id) in enumerate(entries):
        if tone_id:
            if tone_id in id_map:
                print(f"ERROR: Duplicate ID '{tone_id}' at index {i} (first at index {id_map[tone_id]})")
                has_error = True
            else:
                id_map[tone_id] = i

    return not has_error


def build_tones(entries, output_path, token, vcn, speed, volume, cache_dir=None, save_audio_dir=None):
    """Build tone.bin from config entries with TTS synthesis"""
    total_cnt = len(entries)
    if total_cnt == 0:
        print("No entries found")
        return False

    if total_cnt > 65535:
        print(f"Too many entries: {total_cnt} (max 65535)")
        return False

    # Validate for duplicate IDs
    if not validate_entries(entries):
        print("Build aborted due to duplicate IDs")
        return False

    print(f"Building {total_cnt} audio entries...")

    # Create cache directory if specified
    if cache_dir:
        os.makedirs(cache_dir, exist_ok=True)

    # Create save audio directory if specified
    if save_audio_dir:
        os.makedirs(save_audio_dir, exist_ok=True)

    audio_data_list = []
    lengths = []

    for i, (entry_type, content, desc, tone_id) in enumerate(entries):
        desc_str = f"  # {desc}" if desc else ""
        # Generate filename for saving
        if tone_id:
            save_filename = f"{i:03d}_{tone_id}.mp3"
        else:
            save_filename = f"{i:03d}.mp3"

        if entry_type == "empty":
            audio_data_list.append(b"")
            lengths.append(0)
            print(f"  [{i:03d}] (empty){desc_str}")

        elif entry_type == "file":
            file_path = content
            if not file_path.exists():
                print(f"  [{i:03d}] WARNING: File not found: {file_path}, using empty{desc_str}")
                audio_data_list.append(b"")
                lengths.append(0)
            else:
                data = file_path.read_bytes()
                audio_data_list.append(data)
                lengths.append(len(data))
                print(f"  [{i:03d}] @{file_path.name}: {len(data)} bytes{desc_str}")
                # Save audio file
                if save_audio_dir:
                    save_path = Path(save_audio_dir) / save_filename
                    save_path.write_bytes(data)

        elif entry_type == "text":
            text = content
            # Check cache first
            cache_file = None
            if cache_dir:
                cache_file = Path(cache_dir) / f"{i:03d}.mp3"
                if cache_file.exists():
                    data = cache_file.read_bytes()
                    audio_data_list.append(data)
                    lengths.append(len(data))
                    print(f"  [{i:03d}] (cached) {text[:20]}...{desc_str}")
                    # Save audio file
                    if save_audio_dir:
                        save_path = Path(save_audio_dir) / save_filename
                        save_path.write_bytes(data)
                    continue

            # TTS synthesis
            print(f"  [{i:03d}] TTS: {text[:20]}...{desc_str}")
            try:
                data = tts_synthesize(token, text, vcn, speed, volume)
                audio_data_list.append(data)
                lengths.append(len(data))
                print(f"         -> {len(data)} bytes")

                # Save to cache
                if cache_file:
                    cache_file.write_bytes(data)

                # Save audio file
                if save_audio_dir:
                    save_path = Path(save_audio_dir) / save_filename
                    save_path.write_bytes(data)
            except Exception as e:
                print(f"         -> ERROR: {e}, using empty")
                audio_data_list.append(b"")
                lengths.append(0)

    # Write output file
    with open(output_path, "wb") as out:
        out.write(struct.pack("<H", total_cnt))
        for length in lengths:
            out.write(struct.pack("<I", length))
        for data in audio_data_list:
            out.write(data)

    total_size = os.path.getsize(output_path)
    print(f"Output: {output_path} ({total_size} bytes)")
    return True


def generate_header(entries, header_path):
    """Generate tone.h header file with enum definitions"""
    lines = [
        "/**",
        " * @file tone.h",
        " * @brief Tone ID definitions (auto-generated by tone_tool.py)",
        " */",
        "",
        "#ifndef __TONE_H__",
        "#define __TONE_H__",
        "",
        "typedef enum {",
    ]

    for i, (entry_type, content, desc, tone_id) in enumerate(entries):
        # Generate enum name
        if tone_id:
            enum_name = tone_id
        else:
            enum_name = f"TONE_{i:03d}"

        # Build comment parts
        comment_parts = []
        if desc:
            comment_parts.append(desc)
        if entry_type == "text":
            comment_parts.append(f'"{content}"')
        elif entry_type == "file":
            comment_parts.append(f"@{content.name}")
        elif entry_type == "empty":
            comment_parts.append("empty")

        # Add comment
        if comment_parts:
            comment = " | ".join(comment_parts)
            lines.append(f"    {enum_name} = {i},  /* {comment} */")
        else:
            lines.append(f"    {enum_name} = {i},")

    # Add count
    lines.append(f"    TONE_MAX = {len(entries)},")
    lines.append("} tone_id_t;")
    lines.append("")
    lines.append("#endif /* __TONE_H__ */")
    lines.append("")

    with open(header_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))

    print(f"Header: {header_path}")


def generate_header_multi_lang(entries, header_path):
    """Generate tone.h header file from multi-lang entries"""
    lines = [
        "/**",
        " * @file tone.h",
        " * @brief Tone ID definitions (auto-generated by tone_tool.py)",
        " */",
        "",
        "#ifndef __TONE_H__",
        "#define __TONE_H__",
        "",
        "typedef enum {",
    ]

    for i, (tone_id, desc, lang_entries) in enumerate(entries):
        # Generate enum name
        if tone_id:
            enum_name = tone_id
        else:
            enum_name = f"TONE_{i:03d}"

        # Build comment
        comment = desc if desc else ""
        if comment:
            lines.append(f"    {enum_name} = {i},  /* {comment} */")
        else:
            lines.append(f"    {enum_name} = {i},")

    # Add count
    lines.append(f"    TONE_MAX = {len(entries)},")
    lines.append("} tone_id_t;")
    lines.append("")
    lines.append("#endif /* __TONE_H__ */")
    lines.append("")

    with open(header_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))

    print(f"Header: {header_path}")


def generate_legacy_header(texts, header_path):
    """Generate legacy tone.h matching the historical ToneTool output style."""
    header_file = Path(header_path)
    header_file.parent.mkdir(parents=True, exist_ok=True)

    lines = [
        "#ifndef __LISTENAI_TONE_PACKAGE_H__",
        "#define __LISTENAI_TONE_PACKAGE_H__",
        "",
        "enum {",
    ]

    for index, text in enumerate(texts):
        lines.append(f"TONE_ID_{index} = {index},// {index:03d}_{text}.mp3")

    lines.extend(
        [
            "};",
            "#endif",
            "",
        ]
    )

    with open(header_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))

    print(f"Header: {header_path}")


def build_tones_for_lang(entries, lang, output_path, token, tts_settings, cache_dir=None, save_audio_dir=None):
    """Build tone.bin for a specific language from multi-lang entries

    Args:
        entries: list of (id, desc, {lang: (type, content)})
        lang: language code
        output_path: output file path
        token: TTS API token
        tts_settings: dict with vcn, speed, volume for this language
        cache_dir: cache directory (will append /lang)
        save_audio_dir: save audio directory (will append /lang)
    """
    total_cnt = len(entries)
    if total_cnt == 0:
        print(f"[{lang}] No entries found")
        return False

    if total_cnt > 65535:
        print(f"[{lang}] Too many entries: {total_cnt} (max 65535)")
        return False

    # Validate for duplicate IDs
    id_map = {}
    has_error = False
    for i, (tone_id, desc, lang_entries) in enumerate(entries):
        if tone_id:
            if tone_id in id_map:
                print(f"[{lang}] ERROR: Duplicate ID '{tone_id}' at index {i} (first at index {id_map[tone_id]})")
                has_error = True
            else:
                id_map[tone_id] = i
    if has_error:
        print(f"[{lang}] Build aborted due to duplicate IDs")
        return False

    print(f"\n[{lang}] Building {total_cnt} audio entries...")

    vcn = tts_settings.get("vcn", "x2_chongchong")
    speed = tts_settings.get("speed", 50)
    volume = tts_settings.get("volume", 50)

    # Create cache directory if specified
    lang_cache_dir = None
    if cache_dir:
        lang_cache_dir = Path(cache_dir) / lang
        os.makedirs(lang_cache_dir, exist_ok=True)

    # Create save audio directory if specified
    lang_save_dir = None
    if save_audio_dir:
        lang_save_dir = Path(save_audio_dir) / lang
        os.makedirs(lang_save_dir, exist_ok=True)

    audio_data_list = []
    lengths = []

    for i, (tone_id, desc, lang_entries) in enumerate(entries):
        desc_str = f"  # {desc}" if desc else ""

        # Generate filename for saving
        if tone_id:
            save_filename = f"{i:03d}_{tone_id}.mp3"
        else:
            save_filename = f"{i:03d}.mp3"

        # Get entry for this language
        entry_type, content = lang_entries.get(lang, ("empty", ""))

        if entry_type == "empty":
            audio_data_list.append(b"")
            lengths.append(0)
            print(f"  [{i:03d}] (empty){desc_str}")

        elif entry_type == "file":
            file_path = content
            if not file_path.exists():
                print(f"  [{i:03d}] WARNING: File not found: {file_path}, using empty{desc_str}")
                audio_data_list.append(b"")
                lengths.append(0)
            else:
                data = file_path.read_bytes()
                audio_data_list.append(data)
                lengths.append(len(data))
                print(f"  [{i:03d}] @{file_path.name}: {len(data)} bytes{desc_str}")
                # Save audio file
                if lang_save_dir:
                    save_path = lang_save_dir / save_filename
                    save_path.write_bytes(data)

        elif entry_type == "text":
            text = content
            # Check cache first
            cache_file = None
            if lang_cache_dir:
                cache_file = lang_cache_dir / f"{i:03d}.mp3"
                if cache_file.exists():
                    data = cache_file.read_bytes()
                    audio_data_list.append(data)
                    lengths.append(len(data))
                    print(f"  [{i:03d}] (cached) {text[:20]}...{desc_str}")
                    # Save audio file
                    if lang_save_dir:
                        save_path = lang_save_dir / save_filename
                        save_path.write_bytes(data)
                    continue

            # TTS synthesis
            print(f"  [{i:03d}] TTS: {text[:20]}...{desc_str}")
            try:
                data = tts_synthesize(token, text, vcn, speed, volume)
                audio_data_list.append(data)
                lengths.append(len(data))
                print(f"         -> {len(data)} bytes")

                # Save to cache
                if cache_file:
                    cache_file.write_bytes(data)

                # Save audio file
                if lang_save_dir:
                    save_path = lang_save_dir / save_filename
                    save_path.write_bytes(data)
            except Exception as e:
                print(f"         -> ERROR: {e}, using empty")
                audio_data_list.append(b"")
                lengths.append(0)

    # Write output file
    output_dir = os.path.dirname(output_path)
    if output_dir:
        os.makedirs(output_dir, exist_ok=True)
    with open(output_path, "wb") as out:
        out.write(struct.pack("<H", total_cnt))
        for length in lengths:
            out.write(struct.pack("<I", length))
        for data in audio_data_list:
            out.write(data)

    total_size = os.path.getsize(output_path)
    print(f"[{lang}] Output: {output_path} ({total_size} bytes)")
    return True


# ============ Pack (Legacy) ============


def get_audio_files_from_dir(input_dir, ext):
    """Get sorted list of audio files from input directory"""
    input_path = Path(input_dir)
    if not input_path.exists():
        raise FileNotFoundError(f"Input directory not found: {input_dir}")

    files = sorted(input_path.glob(f"*{ext}"))
    return [(f, f.name) for f in files]


def pack_tones(entries, output_path):
    """Pack audio files into tone.bin format (legacy)"""
    total_cnt = len(entries)
    if total_cnt == 0:
        print("No audio files found")
        return False

    if total_cnt > 65535:
        print(f"Too many files: {total_cnt} (max 65535)")
        return False

    print(f"Packing {total_cnt} audio entries...")

    audio_data_list = []
    lengths = []
    for i, (file_path, desc) in enumerate(entries):
        if file_path is None or not file_path.exists():
            audio_data_list.append(b"")
            lengths.append(0)
            print(f"  [{i:03d}] (empty) {desc}")
        else:
            data = file_path.read_bytes()
            audio_data_list.append(data)
            lengths.append(len(data))
            print(f"  [{i:03d}] {file_path.name}: {len(data)} bytes  {desc}")

    with open(output_path, "wb") as out:
        out.write(struct.pack("<H", total_cnt))
        for length in lengths:
            out.write(struct.pack("<I", length))
        for data in audio_data_list:
            out.write(data)

    total_size = os.path.getsize(output_path)
    print(f"Output: {output_path} ({total_size} bytes)")
    return True


def read_tone_layout(input_path):
    """Read tone.bin layout and return metadata for each entry."""
    input_file = Path(input_path)
    if not input_file.exists():
        raise FileNotFoundError(f"Input file not found: {input_path}")

    file_size = input_file.stat().st_size
    if file_size < 2:
        raise ValueError(f"Invalid tone.bin: file too small ({file_size} bytes)")

    with open(input_path, "rb") as f:
        total_cnt = struct.unpack("<H", f.read(2))[0]
        header_size = 2 + 4 * total_cnt
        if file_size < header_size:
            raise ValueError(
                f"Invalid tone.bin: header truncated (need {header_size} bytes, got {file_size})"
            )

        lengths = []
        for _ in range(total_cnt):
            length = struct.unpack("<I", f.read(4))[0]
            lengths.append(length)

    entries = []
    data_offset = header_size
    for index, length in enumerate(lengths):
        data_end = data_offset + length
        if data_end > file_size:
            raise ValueError(
                f"Invalid tone.bin: entry {index} exceeds file size "
                f"(end {data_end}, file {file_size})"
            )

        entries.append(
            {
                "index": index,
                "length": length,
                "data_offset": data_offset,
                "data_end": data_end,
            }
        )
        data_offset = data_end

    if data_offset != file_size:
        raise ValueError(
            f"Invalid tone.bin: trailing data mismatch (expected end {data_offset}, file {file_size})"
        )

    return {
        "total_cnt": total_cnt,
        "header_size": header_size,
        "file_size": file_size,
        "lengths": lengths,
        "entries": entries,
    }


def locate_tone_by_address(input_path, base_addr, target_addr):
    """Locate which tone entry contains the target address."""
    offset = target_addr - base_addr
    if offset < 0:
        raise ValueError(f"Address 0x{target_addr:X} is below base 0x{base_addr:X}")

    layout = read_tone_layout(input_path)

    if offset < layout["header_size"]:
        raise ValueError(
            f"Offset 0x{offset:X} is in tone.bin header "
            f"(header size 0x{layout['header_size']:X})"
        )

    if offset >= layout["file_size"]:
        raise ValueError(f"Offset 0x{offset:X} exceeds tone.bin size 0x{layout['file_size']:X}")

    for entry in layout["entries"]:
        if entry["length"] == 0:
            continue
        if entry["data_offset"] <= offset < entry["data_end"]:
            entry_offset = offset - entry["data_offset"]
            return {
                "address": target_addr,
                "base": base_addr,
                "offset": offset,
                "header_size": layout["header_size"],
                "file_size": layout["file_size"],
                "total_cnt": layout["total_cnt"],
                "lengths": layout["lengths"],
                "index": entry["index"],
                "entry_start": entry["data_offset"],
                "entry_end": entry["data_end"],
                "entry_length": entry["length"],
                "entry_offset": entry_offset,
            }

    raise ValueError(f"Offset 0x{offset:X} does not map to any non-empty tone entry")


# ============ Unpack ============


def unpack_tones(input_path, output_dir, ext, config_path=None):
    """Unpack tone.bin into individual audio files"""
    input_file = Path(input_path)
    if not input_file.exists():
        raise FileNotFoundError(f"Input file not found: {input_path}")

    os.makedirs(output_dir, exist_ok=True)

    layout = read_tone_layout(input_path)
    tone_entries = []
    with open(input_path, "rb") as f:
        total_cnt = layout["total_cnt"]
        print(f"Unpacking {total_cnt} audio files...")

        for entry in layout["entries"]:
            i = entry["index"]
            length = entry["length"]
            if length > 0:
                f.seek(entry["data_offset"])
                data = f.read(length)
                file_name = f"{i:03d}{ext}"
                file_path = os.path.join(output_dir, file_name)
                with open(file_path, "wb") as out:
                    out.write(data)
                print(f"  [{i:03d}] {file_path}: {length} bytes")
                tone_entries.append(("file", file_name))
            else:
                print(f"  [{i:03d}] (empty)")
                tone_entries.append(("empty", None))

    if config_path:
        config_file = Path(config_path)
        suffix = config_file.suffix.lower()

        if suffix in (".yaml", ".yml"):
            # Generate YAML config
            if not HAS_YAML:
                print("WARNING: PyYAML not installed, generating text config instead")
                suffix = ".txt"

        if suffix in (".yaml", ".yml"):
            config_data = {
                "tts": {
                    "vcn": "x2_chongchong",
                    "speed": 50,
                    "volume": 50,
                },
                "tones": [],
            }
            for entry_type, value in tone_entries:
                if entry_type == "file":
                    config_data["tones"].append({"file": value})
                else:
                    config_data["tones"].append({"empty": True})

            with open(config_path, "w", encoding="utf-8") as f:
                yaml.dump(config_data, f, allow_unicode=True, default_flow_style=False, sort_keys=False)
        else:
            # Generate text config
            with open(config_path, "w", encoding="utf-8") as f:
                f.write("# Tone config file\n")
                f.write("# Format:\n")
                f.write("#   text content    - TTS synthesis\n")
                f.write("#   @filename.mp3   - Use existing audio file\n")
                f.write("#   -               - Empty slot\n\n")
                for entry_type, value in tone_entries:
                    if entry_type == "file":
                        f.write(f"@{value}\n")
                    else:
                        f.write("-\n")

        print(f"Config file: {config_path}")

    print(f"Unpacked {total_cnt} files to {output_dir}")
    return True


# ============ Main ============


def main():
    args = parse_args()

    if args.command == "build":
        # Check if multi-language config
        if is_multi_lang_yaml(args.config):
            # Multi-language mode
            languages, tts_settings, entries = parse_yaml_config_multi_lang(args.config)

            # Filter languages if --lang specified
            if args.lang:
                if args.lang not in languages:
                    print(f"ERROR: Language '{args.lang}' not in config. Available: {languages}")
                    exit(1)
                build_languages = [args.lang]
            else:
                build_languages = languages

            print(f"Multi-language build: {build_languages}")

            # Build for each language
            success_all = True
            for lang in build_languages:
                # Generate output path with language in subdirectory
                if "{lang}" in args.output:
                    output_path = args.output.replace("{lang}", lang)
                elif args.save_audio:
                    # If -s is specified, put tone.bin in save_audio/lang/
                    output_name = os.path.basename(args.output)
                    output_path = os.path.join(args.save_audio, lang, output_name)
                else:
                    # Auto-generate: tone.bin -> lang/tone.bin
                    output_dir = os.path.dirname(args.output)
                    output_name = os.path.basename(args.output)
                    if output_dir:
                        output_path = os.path.join(output_dir, lang, output_name)
                    else:
                        output_path = os.path.join(lang, output_name)

                lang_tts = tts_settings.get(lang, {})

                # Apply command line overrides
                if args.vcn:
                    lang_tts["vcn"] = args.vcn
                if args.speed is not None:
                    lang_tts["speed"] = args.speed
                if args.volume is not None:
                    lang_tts["volume"] = args.volume

                success = build_tones_for_lang(
                    entries, lang, output_path, args.token, lang_tts, args.cache, args.save_audio
                )
                if not success:
                    success_all = False

            if not success_all:
                exit(1)

            # Generate header file if specified (same for all languages)
            if args.header:
                generate_header_multi_lang(entries, args.header)

        else:
            # Single-language mode
            result = parse_build_config(args.config)
            if result is None:
                print("ERROR: Failed to parse config")
                exit(1)

            tts_settings, entries = result

            # Merge TTS settings: config file -> command line override
            if tts_settings is None:
                tts_settings = {"vcn": "x2_chongchong", "speed": 50, "volume": 50}

            vcn = args.vcn if args.vcn else tts_settings.get("vcn", "x2_chongchong")
            speed = args.speed if args.speed is not None else tts_settings.get("speed", 50)
            volume = args.volume if args.volume is not None else tts_settings.get("volume", 50)

            success = build_tones(
                entries, args.output, args.token, vcn, speed, volume, args.cache, args.save_audio
            )
            if not success:
                exit(1)

            # Generate header file if specified
            if args.header:
                generate_header(entries, args.header)

    elif args.command == "pack":
        input_path = Path(args.input)
        if input_path.is_file():
            entries = parse_legacy_config(args.input)
        else:
            entries = get_audio_files_from_dir(args.input, args.ext)
        pack_tones(entries, args.output)

    elif args.command == "unpack":
        unpack_tones(args.input, args.output, args.ext, args.config)

    elif args.command == "locate":
        try:
            result = locate_tone_by_address(args.input, args.base, args.addr)
        except (FileNotFoundError, ValueError) as e:
            print(f"ERROR: {e}")
            exit(1)

        print("Tone layout:")
        print(f"  total_cnt:    {result['total_cnt']}")
        print(f"  header_size:  {format_hex_dec(result['header_size'])}")
        print(f"  file_size:    {format_hex_dec(result['file_size'])}")
        print("  slot_lengths:")
        for index, length in enumerate(result["lengths"]):
            marker = "  <- match" if index == result["index"] else ""
            print(f"    [{index:03d}] {format_hex_dec(length)}{marker}")

        print("Matched tone entry:")
        print(f"  address:      {format_hex_dec(result['address'])}")
        print(f"  base:         {format_hex_dec(result['base'])}")
        print(f"  offset:       {format_hex_dec(result['offset'])}")
        print(f"  index:        {result['index']}")
        print(f"  entry_start:  {format_hex_dec(result['entry_start'])}")
        print(f"  entry_end:    {format_hex_dec(result['entry_end'])}")
        print(f"  entry_length: {format_hex_dec(result['entry_length'])}")
        print(f"  entry_offset: {format_hex_dec(result['entry_offset'])}")

    elif args.command == "header":
        try:
            texts = parse_header_texts(args.texts)
            if args.tone_bin:
                tone_layout = read_tone_layout(args.tone_bin)
                text_count = len(texts)
                tone_count = tone_layout["total_cnt"]
                if text_count != tone_count:
                    raise ValueError(
                        f"Text entry count {text_count} does not match tone.bin entry count {tone_count}"
                    )
            generate_legacy_header(texts, args.output)
        except (FileNotFoundError, ValueError) as e:
            print(f"ERROR: {e}")
            exit(1)


if __name__ == "__main__":
    main()
