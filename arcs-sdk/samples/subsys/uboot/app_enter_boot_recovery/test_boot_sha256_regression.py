#!/usr/bin/env python3

from pathlib import Path
import sys

REPO_ROOT = Path(__file__).resolve().parents[4]
BOOT_SHA256 = REPO_ROOT / "system" / "uboot" / "src" / "boot_sha256.c"


def require(condition: bool, message: str, errors: list[str]) -> None:
    if not condition:
        errors.append(message)


def main() -> int:
    errors: list[str] = []
    text = BOOT_SHA256.read_text(encoding="utf-8")

    require(
        'CSK_CRYPTO_SET_HASH_MODE | CSK_CRYPTO_RESET_HASH' not in text,
        "boot sha256 still combines RESET_HASH and SET_HASH_MODE in one CRYPTO_Control call",
        errors,
    )
    require(
        'CRYPTO_Control(sha_ctx->crypto_res, CSK_CRYPTO_RESET_HASH, 0)' in text,
        "boot sha256 no longer issues a dedicated RESET_HASH control call before hashing",
        errors,
    )
    require(
        'CRYPTO_Control(sha_ctx->crypto_res, CSK_CRYPTO_SET_HASH_MODE, CSK_CRYPTO_HASH_SHA256)' in text,
        "boot sha256 no longer issues a dedicated SET_HASH_MODE control call",
        errors,
    )
    require(
        '#include "cache.h"' in text,
        "boot sha256 is missing cache.h include for cache maintenance",
        errors,
    )
    require(
        'HAL_FlushDCache_by_Addr((uint32_t *)data, len);' in text,
        "boot sha256 does not flush source cache before CRYPTO_Hash_Update",
        errors,
    )
    require(
        'CRYPTO_Hash_Final(' not in text,
        "boot sha256 still relies on CRYPTO_Hash_Final(NULL, 0), which returns an all-zero digest on board",
        errors,
    )
    require(
        'CRYPTO_Hash(' in text and 'final_chunk ? digest_words : NULL' in text,
        "boot sha256 no longer drives the HAL hash engine directly for the final chunk",
        errors,
    )

    if errors:
        for error in errors:
            print(f"FAIL: {error}")
        return 1

    print("PASS: boot sha256 keeps reset/mode control separated and flushes source cache before hashing")
    return 0


if __name__ == "__main__":
    sys.exit(main())
