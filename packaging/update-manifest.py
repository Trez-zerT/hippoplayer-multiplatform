#!/usr/bin/env python3
"""Write the cross-platform update manifest published with a GitHub release."""
import argparse
import hashlib
import json
import pathlib


def sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--release-dir", required=True)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--notes-file", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--repo", default="Trez-zerT/hippoplayer-multiplatform")
    args = parser.parse_args()

    release_dir = pathlib.Path(args.release_dir)
    version = args.version
    tag = args.tag
    patterns = {
        "windows-x64-installed": f"HippoPlayer-{version}-windows-x64-setup.exe",
        "windows-x64-portable": f"HippoPlayer-{version}-windows-x64.zip",
        "macos-arm64": f"HippoPlayer-{version}-macOS-arm64.pkg",
        "macos-x86_64": f"HippoPlayer-{version}-macOS-x86_64.pkg",
        "linux-x86_64": f"HippoPlayer-{version}-linux-x86_64.AppImage",
        "linux-aarch64": f"HippoPlayer-{version}-linux-aarch64.AppImage",
    }
    assets = {}
    for key, filename in patterns.items():
        files = sorted(release_dir.rglob(filename))
        if not files:
            continue
        path = files[0]
        assets[key] = {
            "asset": filename,
            "url": f"https://github.com/{args.repo}/releases/download/{tag}/{filename}",
            "sha256": sha256(path),
            "size": path.stat().st_size,
        }
    if "windows-x64-installed" not in assets or "windows-x64-portable" not in assets:
        raise SystemExit("Windows installer and portable ZIP are required for the update manifest")

    notes = pathlib.Path(args.notes_file).read_text(encoding="utf-8").strip()
    manifest = {
        "version": version,
        "tag": tag,
        "release_url": f"https://github.com/{args.repo}/releases/tag/{tag}",
        "notes": notes,
        "assets": assets,
    }
    pathlib.Path(args.output).write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )
    print(f"Wrote {args.output} with {len(assets)} assets")


if __name__ == "__main__":
    main()
