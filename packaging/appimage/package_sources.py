#!/usr/bin/env python3
"""Write the source manifest for one Ubuntu-built AppImage."""

import hashlib
import re
import shlex
import subprocess
import sys
from collections import defaultdict
from pathlib import Path
from urllib.parse import urlparse


def command(*args):
    return subprocess.check_output(args, text=True)


def bundled_packages(appdir):
    packages = {
        notice.parent.name
        for notice in (appdir / "usr/share/doc").glob("*/copyright")
    }
    translations = set((appdir / "usr/translations").glob("*.qm"))
    if translations:
        packages.add("qt6-translations-l10n")
    installed_names = {
        Path(path).name
        for path in command("dpkg-query", "-L", *sorted(packages)).splitlines()
    }
    # Check that every bundled ELF besides the analyzer is represented.
    for path in appdir.rglob("*"):
        if path.is_symlink() or not path.is_file():
            continue
        if path in translations:
            if path.name not in installed_names:
                raise ValueError(f"No Ubuntu package found for {path.name}")
            continue
        if path.name in installed_names:
            continue
        if path == appdir / "usr/bin/dmr_analyzer":
            continue
        with path.open("rb") as stream:
            if stream.read(4) == b"\x7fELF":
                raise ValueError(f"No Ubuntu package found for {path.name}")
    return sorted(packages)


def sources(packages):
    fields = "${Package}\t${Version}\t${source:Package}\t${source:Version}\n"
    grouped = defaultdict(list)
    for line in command("dpkg-query", "-W", "-f=" + fields, *packages).splitlines():
        binary, version, source, source_version = line.split("\t")
        grouped[source, source_version].append((binary, version))
    return grouped


def source_files(name, version):
    output = command(
        "apt-get", "--print-uris", "--only-source", "source", f"{name}={version}"
    )
    links = []
    for line in output.splitlines():
        if not line.startswith("'"):
            continue
        url, filename, *_ = shlex.split(line)
        parsed = urlparse(url)
        if parsed.scheme not in {"http", "https"}:
            raise ValueError(f"Expected a network URL for {filename}")
        if parsed.hostname in {"archive.ubuntu.com", "security.ubuntu.com",
                               "ports.ubuntu.com"}:
            url = parsed._replace(scheme="https").geturl()
        links.append((filename, url))
    if len(links) < 2 or not any(name.endswith(".dsc") for name, _ in links):
        raise ValueError(f"Incomplete source links for {name} {version}")
    return sorted(links)


def main(appdir, appimage, revision, archive, output):
    with appimage.open("rb") as stream:
        runtime = re.search(
            rb"https://github\.com/AppImage/type2-runtime/commit/([0-9a-f]{7,40})\b",
            stream.read(2 * 1024 * 1024),
        )
        if not runtime:
            raise ValueError("The AppImage runtime has no source revision")
        stream.seek(0)
        checksum = hashlib.file_digest(stream, "sha256").hexdigest()
    runtime_revision = runtime[1].decode()
    runtime_project = "https://github.com/AppImage/type2-runtime"
    runtime_tree = f"{runtime_project}/blob/{runtime_revision}"
    grouped = sources(bundled_packages(appdir))
    lines = [
        f"# Sources for {appimage.name}",
        "",
        f"AppImage SHA-256 `{checksum}`",
        "",
        "## DMR Analyzer",
        "",
        f"The analyzer source is commit `{revision}`. The accompanying",
        f"[source archive]({archive}) includes the build and packaging scripts.",
        "",
        "## AppImage runtime",
        "",
        f"The executable runtime identifies commit `{runtime_revision}`.",
        f"[Runtime source]({runtime_project}/commit/{runtime_revision}) · "
        f"[Build instructions]({runtime_tree}/BUILD.md) · "
        f"[Dependencies and patches]"
        f"({runtime_tree}/scripts/common/install-dependencies.sh) · "
        f"[Build environment]({runtime_tree}/scripts/docker/Dockerfile)",
        "",
        "The runtime identifies its Git revision. The exact revisions of",
        "statically linked Alpine packages have not been verified.",
        "",
        "## Ubuntu packages",
        "",
        "Each row links the matching source descriptor and all files in that",
        "Ubuntu source package.",
        "",
        "| Source package and version | Included binary packages and versions "
        "| Source files |",
        "| --- | --- | --- |",
    ]
    for (name, version), binaries in sorted(grouped.items()):
        packages = ", ".join(
            f"`{package} {binary_version}`"
            for package, binary_version in sorted(binaries)
        )
        links = " · ".join(
            f"[{filename}]({url})"
            for filename, url in source_files(name, version)
        )
        lines.append(f"| `{name} {version}` | {packages} | {links} |")
    output.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    if len(sys.argv) != 6:
        sys.exit(
            "Usage: package_sources.py APPDIR APPIMAGE COMMIT SOURCE_ARCHIVE OUTPUT"
        )
    _, appdir, appimage, revision, archive, output = sys.argv
    main(Path(appdir), Path(appimage), revision, archive, Path(output))
