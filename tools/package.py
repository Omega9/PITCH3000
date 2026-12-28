#!/usr/bin/env python3
"""Package PITCH3000 release artifacts into one archive per platform.

The archive always contains both plugin formats:
  PITCH3000.vst3  (VST3 bundle)
  PITCH3000.clap  (CLAP module)
plus INSTALL.txt and LICENSE.

Only the Python standard library is required.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
PLATFORMS = ("linux-x86_64", "win64", "macos-universal")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", required=True, choices=PLATFORMS)
    parser.add_argument("--build-dir", default="build", help="CMake build directory")
    parser.add_argument("--config", default="Release", help="Build configuration")
    parser.add_argument("--output-dir", default="dist", help="Output directory")
    parser.add_argument(
        "--version",
        default=None,
        help="Release version (default: contents of VERSION in the repository root)",
    )
    return parser.parse_args()


def read_version(override: str | None) -> str:
    if override:
        return override.strip()
    version_file = REPO_ROOT / "VERSION"
    if not version_file.is_file():
        raise SystemExit(f"VERSION file not found: {version_file}")
    version = version_file.read_text(encoding="utf-8").strip()
    if not version:
        raise SystemExit(f"VERSION file is empty: {version_file}")
    return version


def find_artifact(build_dir: Path, config: str, preferred_format: str, filename: str) -> Path:
    artefacts_root = build_dir / "PITCH3000_artefacts"
    preferred = artefacts_root / config / preferred_format / filename
    if preferred.exists():
        return preferred

    # Older/newer JUCE generators occasionally put the same artifact one
    # directory deeper or under a different configuration name.
    candidates = [
        path
        for path in artefacts_root.rglob(filename)
        if ".dSYM" not in path.parts and "CMakeFiles" not in path.parts
    ]
    if not candidates:
        raise SystemExit(
            f"Artifact {filename} not found under {artefacts_root} "
            f"(expected {preferred})"
        )
    candidates.sort(key=lambda path: (len(path.parts), str(path)))
    return candidates[0]


def check_artifact(path: Path) -> None:
    if not path.exists():
        raise SystemExit(f"Missing artifact: {path}")
    if path.is_dir():
        has_file = any(file.is_file() and file.stat().st_size > 0 for file in path.rglob("*"))
        if not has_file:
            raise SystemExit(f"Artifact directory is empty: {path}")
    elif path.stat().st_size <= 0:
        raise SystemExit(f"Artifact file is empty: {path}")


def copy_artifact(source: Path, destination: Path) -> None:
    if source.is_dir():
        shutil.copytree(source, destination, symlinks=True)
    else:
        shutil.copy2(source, destination)


def install_text(version: str, platform: str) -> str:
    lines = [
        f"PITCH3000 {version}",
        "",
        "This archive contains both plugin formats:",
        "  PITCH3000.vst3  - VST3",
        "  PITCH3000.clap  - CLAP",
        "",
    ]
    if platform == "linux-x86_64":
        lines += [
            "Installation (Linux x86_64):",
            "  mkdir -p ~/.vst3 ~/.clap",
            "  cp -r PITCH3000.vst3 ~/.vst3/",
            "  cp PITCH3000.clap ~/.clap/",
            "Then rescan plugins in your host.",
        ]
    elif platform == "win64":
        lines += [
            "Installation (Windows x64):",
            "  Copy PITCH3000.vst3 to C:\\Program Files\\Common Files\\VST3\\",
            "  Copy PITCH3000.clap to a CLAP folder scanned by your host",
            "  (usually C:\\Program Files\\Common Files\\CLAP\\).",
            "If you cannot write to Program Files, copy the files to a per-user",
            "folder and point your host to it.",
        ]
    else:
        lines += [
            "Installation (macOS, universal Intel + Apple Silicon):",
            "  mkdir -p ~/Library/Audio/Plug-Ins/VST3 ~/Library/Audio/Plug-Ins/CLAP",
            "  cp -R PITCH3000.vst3 ~/Library/Audio/Plug-Ins/VST3/",
            "  cp -R PITCH3000.clap ~/Library/Audio/Plug-Ins/CLAP/",
            "Use /Library/Audio/Plug-Ins/... instead for all users.",
        ]
    lines.append("")
    return "\n".join(lines)


def zip_directory(root: Path, arc_root: str, destination: Path) -> None:
    with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for dirpath, dirnames, filenames in os.walk(root):
            dirnames.sort()
            filenames.sort()
            current = Path(dirpath)
            relative = current.relative_to(root)
            for filename in filenames:
                full = current / filename
                arcname = (Path(arc_root) / relative / filename).as_posix()
                archive.write(full, arcname)


def create_archive(staging_root: Path, archive_path: Path, platform: str, archive_stem: str) -> None:
    if platform == "linux-x86_64":
        with tarfile.open(archive_path, "w:gz") as archive:
            archive.add(staging_root, arcname=archive_stem, recursive=True)
        return

    if platform == "macos-universal" and sys.platform == "darwin" and shutil.which("ditto"):
        subprocess.run(
            ["ditto", "-c", "-k", "--keepParent", str(staging_root), str(archive_path)],
            check=True,
        )
        return

    zip_directory(staging_root, archive_stem, archive_path)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> int:
    args = parse_args()
    version = read_version(args.version)
    build_dir = Path(args.build_dir).expanduser().resolve()
    output_dir = Path(args.output_dir).expanduser().resolve()
    output_dir.mkdir(parents=True, exist_ok=True)

    vst3 = find_artifact(build_dir, args.config, "VST3", "PITCH3000.vst3")
    clap = find_artifact(build_dir, args.config, "CLAP", "PITCH3000.clap")
    check_artifact(vst3)
    check_artifact(clap)

    archive_stem = f"PITCH3000-{version}-{args.platform}"
    extension = ".tar.gz" if args.platform == "linux-x86_64" else ".zip"
    archive_path = output_dir / (archive_stem + extension)
    if archive_path.exists():
        archive_path.unlink()

    with tempfile.TemporaryDirectory(prefix="pitch3000-package-") as temp_dir:
        staging_root = Path(temp_dir) / archive_stem
        staging_root.mkdir(parents=True)
        copy_artifact(vst3, staging_root / "PITCH3000.vst3")
        copy_artifact(clap, staging_root / "PITCH3000.clap")
        (staging_root / "INSTALL.txt").write_text(
            install_text(version, args.platform), encoding="utf-8"
        )
        license_file = REPO_ROOT / "LICENSE"
        if license_file.is_file():
            shutil.copy2(license_file, staging_root / "LICENSE")
        create_archive(staging_root, archive_path, args.platform, archive_stem)

    digest = sha256(archive_path)
    checksum_path = output_dir / (archive_path.name + ".sha256")
    checksum_path.write_text(f"{digest}  {archive_path.name}\n", encoding="utf-8")

    print(f"VST3: {vst3}")
    print(f"CLAP: {clap}")
    print(f"Archive: {archive_path} ({archive_path.stat().st_size} bytes)")
    print(f"SHA256: {digest}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
