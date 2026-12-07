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
        # GitHub's Ubuntu runners use a local list of official Ubuntu mirrors.
        # APT prints the mirror-list URI without selecting a download host.
        runner_pool = "/etc/apt/apt-mirrors.txt/pool/"
        if parsed.scheme == "mirror+file" and parsed.path.startswith(runner_pool):
            pool_path = parsed.path.removeprefix(runner_pool)
            url = f"https://archive.ubuntu.com/ubuntu/pool/{pool_path}"
            parsed = urlparse(url)
        if parsed.scheme not in {"http", "https"}:
            raise ValueError(f"Expected a public source URL for {filename}: {url}")
        if parsed.hostname in {"archive.ubuntu.com", "security.ubuntu.com",
                               "ports.ubuntu.com"}:
            url = parsed._replace(scheme="https").geturl()
        links.append((filename, url))
    if len(links) < 2 or not any(name.endswith(".dsc") for name, _ in links):
        raise ValueError(f"Incomplete source links for {name} {version}")
    return sorted(links)


def alpine_sources(runtime_prefix):
    # appimagetool writes the AppImage checksum into the runtime's
    # .digest_md5 section. Restore its original bytes for the comparison.
    runtime = bytearray(runtime_prefix[:944632])
    runtime[0xE3900:0xE3910] = bytes(16)
    audited = "617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46"
    if hashlib.sha256(runtime).hexdigest() != audited:
        return [
            "The exact revisions of statically linked Alpine packages have",
            "not been verified for this runtime binary.",
        ]
    manifest = Path(__file__).resolve().parents[2] / "SOURCES.md"
    heading = "### Alpine 3.21 packages"
    section = manifest.read_text(encoding="utf-8").split(f"\n{heading}\n", 1)[1]
    return [heading, *section.split("\n## ", 1)[0].rstrip().splitlines()]


def main(appdir, appimage, revision, archive, output):
    with appimage.open("rb") as stream:
        runtime_prefix = stream.read(2 * 1024 * 1024)
        runtime = re.search(
            rb"https://github\.com/AppImage/type2-runtime/commit/([0-9a-f]{7,40})\b",
            runtime_prefix,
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
        *alpine_sources(runtime_prefix),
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
