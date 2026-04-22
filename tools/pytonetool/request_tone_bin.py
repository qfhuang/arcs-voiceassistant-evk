#!/usr/bin/env python3

import argparse
import getpass
import hashlib
import json
import sys
from pathlib import Path
from urllib import error, request


MANIFEST_PATH = "/v1/tts/tone-bin"
DOWNLOAD_CHUNK_SIZE = 64 * 1024
DEFAULT_BASE_URL = "http://api.listenai.com"
DEFAULT_PACKAGE_TYPE = "raw"


class ToneBinScriptError(RuntimeError):
    pass


def read_texts_file(path):
    text_path = Path(path)

    try:
        raw_text = text_path.read_text(encoding="utf-8")
    except OSError as exc:
        raise ToneBinScriptError(f"failed to read texts file: {text_path}") from exc

    texts = [line.strip() for line in raw_text.splitlines() if line.strip()]
    if not 1 <= len(texts) <= 200:
        raise ToneBinScriptError("texts count must be between 1 and 200 after removing blank lines")

    return texts


def build_manifest_request(base_url, token, texts, package_type=DEFAULT_PACKAGE_TYPE):
    normalized_base_url = base_url.rstrip("/")
    payload = {"texts": texts}

    if package_type == "raw":
        payload["packageType"] = "raw"
    elif package_type != "romfs":
        raise ToneBinScriptError(f"unsupported package type: {package_type}")

    body = json.dumps(payload, ensure_ascii=False).encode("utf-8")

    return request.Request(
        f"{normalized_base_url}{MANIFEST_PATH}",
        data=body,
        headers={
            "Authorization": f"Bearer {token}",
            "Content-Type": "application/json",
        },
        method="POST",
    )


def request_manifest(base_url, token, texts, package_type, timeout):
    req = build_manifest_request(base_url, token, texts, package_type=package_type)

    try:
        with request.urlopen(req, timeout=timeout) as response:
            payload = response.read()
    except error.HTTPError as exc:
        body = exc.read().decode("utf-8", errors="replace")
        raise ToneBinScriptError(
            f"manifest request failed with HTTP {exc.code}: {body}"
        ) from exc
    except error.URLError as exc:
        raise ToneBinScriptError(f"manifest request failed: {exc.reason}") from exc

    try:
        return json.loads(payload.decode("utf-8"))
    except json.JSONDecodeError as exc:
        raise ToneBinScriptError("manifest response is not valid JSON") from exc


def extract_manifest_data(manifest):
    data = manifest.get("data")
    if not isinstance(data, dict):
        raise ToneBinScriptError("manifest response missing data object")

    url = data.get("url")
    if not url:
        raise ToneBinScriptError("manifest response missing data.url")

    return {
        "id": manifest.get("id"),
        "message": manifest.get("message"),
        "url": url,
        "size": data.get("size"),
        "md5": data.get("md5"),
    }


def cleanup_output(output_path):
    path = Path(output_path)
    try:
        if path.exists():
            path.unlink()
    except OSError:
        pass


def download_tone_bin(url, output_path, expected_size=None, expected_md5=None, timeout=60):
    output_path = Path(output_path)
    output_path.parent.mkdir(parents=True, exist_ok=True)

    md5_ctx = hashlib.md5()
    total_size = 0

    try:
        with request.urlopen(url, timeout=timeout) as response:
            with output_path.open("wb") as file_obj:
                while True:
                    chunk = response.read(DOWNLOAD_CHUNK_SIZE)
                    if not chunk:
                        break
                    file_obj.write(chunk)
                    md5_ctx.update(chunk)
                    total_size += len(chunk)
    except error.HTTPError as exc:
        cleanup_output(output_path)
        body = exc.read().decode("utf-8", errors="replace")
        raise ToneBinScriptError(
            f"tone.bin download failed with HTTP {exc.code}: {body}"
        ) from exc
    except (error.URLError, OSError) as exc:
        cleanup_output(output_path)
        raise ToneBinScriptError(f"tone.bin download failed: {exc}") from exc

    actual_md5 = md5_ctx.hexdigest()

    if expected_size is not None and total_size != int(expected_size):
        cleanup_output(output_path)
        raise ToneBinScriptError(
            f"downloaded tone.bin size mismatch: expected {expected_size}, got {total_size}"
        )

    if expected_md5 is not None and actual_md5.lower() != str(expected_md5).lower():
        cleanup_output(output_path)
        raise ToneBinScriptError(
            f"downloaded tone.bin md5 mismatch: expected {expected_md5}, got {actual_md5}"
        )

    return {"size": total_size, "md5": actual_md5}


def parse_args(argv=None):
    parser = argparse.ArgumentParser(
        description="Request /v1/tts/tone-bin and download tone.bin locally."
    )
    parser.add_argument(
        "--base-url",
        default=DEFAULT_BASE_URL,
        help=f"Service base URL, default: {DEFAULT_BASE_URL}",
    )
    parser.add_argument(
        "--texts-file",
        required=True,
        help="Input text file path, one text per line",
    )
    parser.add_argument(
        "--token",
        help="Device JWT token; if omitted, the script prompts securely in the console",
    )
    parser.add_argument(
        "--package-type",
        choices=("raw", "romfs"),
        default=DEFAULT_PACKAGE_TYPE,
        help="Package format: raw sends packageType=raw, romfs omits packageType",
    )
    parser.add_argument(
        "--output",
        default="tone.bin",
        help="Local output path for tone.bin",
    )
    parser.add_argument(
        "--timeout",
        type=int,
        default=60,
        help="HTTP timeout in seconds",
    )
    return parser.parse_args(argv)


def resolve_token(cli_token):
    if cli_token is not None:
        token = cli_token.strip()
    else:
        token = getpass.getpass("Device JWT token: ").strip()

    if not token:
        raise ToneBinScriptError("device JWT token is required")

    return token


def main(argv=None):
    args = parse_args(argv)

    try:
        texts = read_texts_file(args.texts_file)
        token = resolve_token(args.token)
        manifest = request_manifest(
            args.base_url,
            token,
            texts,
            args.package_type,
            args.timeout,
        )
        manifest_data = extract_manifest_data(manifest)
        download_result = download_tone_bin(
            manifest_data["url"],
            args.output,
            expected_size=manifest_data["size"],
            expected_md5=manifest_data["md5"],
            timeout=args.timeout,
        )

        print(f"id: {manifest_data['id'] or '-'}")
        if manifest_data["message"]:
            print(f"message: {manifest_data['message']}")
        print(f"url: {manifest_data['url']}")
        print(f"size: {download_result['size']}")
        print(f"md5: {download_result['md5']}")
        print(f"saved: {Path(args.output).resolve()}")
        return 0
    except ToneBinScriptError as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
