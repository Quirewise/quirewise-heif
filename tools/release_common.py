#!/usr/bin/env python3
"""Shared helpers for quirewise-heif release packaging and verification.

Archive creation/extraction, deterministic tar/zip handling, checksum
manifests, forbidden-literal/encoding scans and install-tree packaging.
Used by tools/make_release.py; standard library only.
"""
from __future__ import annotations

import gzip
import hashlib
import os
import platform
import re
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path


PACKAGE = "quirewise-heif"
FIXED_EPOCH = 1767225600  # 2026-01-01T00:00:00Z
FIXED_ZIP_TIME = (2026, 1, 1, 0, 0, 0)
BINARY_EXT = {".avif", ".heic", ".rgb24", ".yuv", ".bin", ".hevc", ".meta",
              ".a", ".lib", ".dll", ".exe", ".so", ".pdb", ".obj", ".o",
              ".dylib"}

CMAKE_DIR = "lib/cmake/QuirewiseHeif"
REQUIRED_DOCS = (
    "share/doc/quirewise-heif/README.md",
    "share/doc/quirewise-heif/LICENSE",
    "share/doc/quirewise-heif/DEPENDENCIES.md",
    "share/doc/quirewise-heif/CAPABILITY-MATRIX.md",
    "share/doc/quirewise-heif/PROVENANCE.md",
    "share/doc/quirewise-heif/THIRD_PARTY_NOTICES.md",
)
REQUIRED_CMAKE = (
    CMAKE_DIR + "/QuirewiseHeifConfig.cmake",
    CMAKE_DIR + "/QuirewiseHeifConfigVersion.cmake",
    CMAKE_DIR + "/QuirewiseHeifTargets.cmake",
    CMAKE_DIR + "/QuirewiseHeifTargets-release.cmake",
)
REQUIRED_HEADER = "include/quirewise/heif/heif.h"

# Local/internal path literals and identifiers that must not appear in any
# tracked text file, release archive or extracted documentation.  The tokens
# are assembled from fragments so this scanner does not match its own source.
_TMP_TOKEN = "." + "tmp"
_AGENT_TOKEN = "." + "agent"
_EVIDENCE_TOKEN = "evid" + "ence"
_PYCACHE_TOKEN = "__py" + "cache__"
FORBIDDEN_TEXT = (
    (re.compile(r"\." + "tmp" + r"\b"), _TMP_TOKEN),
    (re.compile(r"\." + "agent" + r"\b"), _AGENT_TOKEN),
    (re.compile(_EVIDENCE_TOKEN + "/"), _EVIDENCE_TOKEN + "/"),
    (re.compile("libr" + "aries" + r"[\\/]" + "quire" + "wise"),
     "libraries path"),
    (re.compile(r"[A-Za-z]" + ":" + r"\\"), "drive path"),
    (re.compile(r"\bC0[1-7]\b"), "internal card id C0x"),
    (re.compile(r"\bG0[0-9]\b"), "internal card id G0x"),
    (re.compile(r"\bI0[0-9]\b"), "internal card id I0x"),
    (re.compile(r"\bI1[0-9]\b"), "internal card id I1x"),
    (re.compile(r"\bT0[0-9]\b"), "internal card id T0x"),
    (re.compile(_PYCACHE_TOKEN), "python cache directory"),
    (re.compile(r"\bverify" + "-c\b"), "review tag"),
    (re.compile("ADDEN" + "DUM"), "internal addendum"),
)
FORBIDDEN_ENTRY_PARTS = {_PYCACHE_TOKEN, _TMP_TOKEN, _AGENT_TOKEN,
                         _EVIDENCE_TOKEN, "inte" + "grated"}
ALLOWED_HIDDEN = {".github", ".gitignore", ".gitattributes"}


def is_binary_file(path: Path) -> bool:
    name = path.name.lower()
    return (path.suffix.lower() in BINARY_EXT or ".so." in name or
            name.endswith(".dll.a"))


def normalize_tree_lf(root: Path) -> int:
    """Rewrite text files under root as UTF-8 without BOM and with LF endings.
    Returns the number of files changed."""
    changed = 0
    for path in sorted(root.rglob("*")):
        if not path.is_file() or is_binary_file(path):
            continue
        raw = path.read_bytes()
        new = raw[3:] if raw.startswith(b"\xef\xbb\xbf") else raw
        new = new.replace(b"\r\n", b"\n")
        if new != raw:
            path.write_bytes(new)
            changed += 1
    return changed


def run(command, cwd=None, env=None, check=True, capture=False):
    printable = " ".join(str(part) for part in command)
    print("+", printable, flush=True)
    if capture:
        proc = subprocess.run([str(p) for p in command], cwd=cwd, env=env,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True)
        if proc.stdout:
            sys.stdout.write(proc.stdout)
            sys.stdout.flush()
        if check and proc.returncode != 0:
            raise SystemExit("command failed (%d): %s" % (proc.returncode, printable))
        return proc.returncode, proc.stdout
    proc = subprocess.run([str(p) for p in command], cwd=cwd, env=env)
    if check and proc.returncode != 0:
        raise SystemExit("command failed (%d): %s" % (proc.returncode, printable))
    return proc.returncode


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def read_version(repo: Path) -> str:
    text = (repo / "CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(r"project\s*\(\s*quirewise-heif\s+VERSION\s+([0-9.]+)", text)
    if not match:
        raise SystemExit("cannot determine project version from CMakeLists.txt")
    return match.group(1)


def platform_tag() -> str:
    if sys.platform.startswith("win"):
        os_name = "windows"
    elif sys.platform == "darwin":
        os_name = "macos"
    elif sys.platform.startswith("linux"):
        os_name = "linux"
    else:
        os_name = sys.platform
    machine = platform.machine().lower()
    arch = {"x86_64": "x64", "amd64": "x64", "aarch64": "arm64",
            "arm64": "arm64"}.get(machine, machine or "unknown")
    return "%s-%s" % (os_name, arch)


def runtime_env(extra_dirs):
    env = os.environ.copy()
    dirs = [str(d) for d in extra_dirs if d]
    if os.name == "nt":
        env["PATH"] = os.pathsep.join(dirs + [env.get("PATH", "")])
    else:
        lib_dirs = [d for d in dirs if Path(d).name in ("lib", "bin")]
        env["LD_LIBRARY_PATH"] = os.pathsep.join(
            lib_dirs + [env.get("LD_LIBRARY_PATH", "")])
        bin_dirs = [d for d in dirs if Path(d).name == "bin"]
        env["PATH"] = os.pathsep.join(bin_dirs + [env.get("PATH", "")])
    return env


def clean_env():
    env = os.environ.copy()
    if os.name == "nt":
        root = env.get("SystemRoot") or env.get("WINDIR") or ""
        if root:
            env["PATH"] = os.pathsep.join([os.path.join(root, "System32"), root])
        else:
            env["PATH"] = ""
        env.pop("LD_LIBRARY_PATH", None)
    else:
        env["PATH"] = "/usr/bin:/bin"
        env.pop("LD_LIBRARY_PATH", None)
    return env


def find_program(root: Path, stem: str):
    candidates = [p for p in root.rglob(stem + "*")
                  if p.is_file() and p.suffix in ("", ".exe")]
    for path in candidates:
        if path.name in (stem, stem + ".exe"):
            return path
    return candidates[0] if candidates else None


def find_first(root: Path, predicate):
    for path in sorted(root.rglob("*")):
        if path.is_file() and predicate(path.relative_to(root).as_posix()):
            return path
    return None


# ---------------------------------------------------------------------------
# Archives, manifests and checks
# ---------------------------------------------------------------------------


def archive_tree(source_dir: Path, base_name: str, dist: Path,
                 root_prefix: str = "") -> list[Path]:
    """Write a deterministic <base_name>.tar.gz and .zip from a tree."""
    files = sorted(path for path in source_dir.rglob("*") if path.is_file())
    if not files:
        raise SystemExit("archive source is empty: %s" % source_dir)
    tar_path = dist / (base_name + ".tar.gz")
    with tar_path.open("wb") as raw:
        with gzip.GzipFile(filename="", mode="wb", fileobj=raw,
                           mtime=FIXED_EPOCH, compresslevel=9) as gz:
            with tarfile.open(fileobj=gz, mode="w") as archive:
                for path in files:
                    rel = path.relative_to(source_dir).as_posix()
                    arc = root_prefix + rel
                    info = archive.gettarinfo(str(path), arcname=arc)
                    info.mtime = FIXED_EPOCH
                    info.uid = info.gid = 0
                    info.uname = info.gname = ""
                    info.mode = 0o644
                    with path.open("rb") as handle:
                        archive.addfile(info, handle)
    zip_path = dist / (base_name + ".zip")
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as archive:
        for path in files:
            rel = path.relative_to(source_dir).as_posix()
            arc = root_prefix + rel
            info = zipfile.ZipInfo(arc, date_time=FIXED_ZIP_TIME)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            archive.writestr(info, path.read_bytes())
    print("archived %s (%d files)" % (base_name, len(files)))
    return [tar_path, zip_path]


def extract_tar(archive: Path, target: Path):
    target.mkdir(parents=True, exist_ok=True)
    with tarfile.open(archive, "r:gz") as handle:
        try:
            handle.extractall(target, filter="data")
        except TypeError:
            handle.extractall(target)


def extract_zip(archive: Path, target: Path):
    target.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive) as handle:
        handle.extractall(target)


def tree_map(root: Path) -> dict:
    return {p.relative_to(root).as_posix(): sha256_file(p)
            for p in sorted(root.rglob("*")) if p.is_file()}


def check_pair_consistency(tar_path: Path, zip_path: Path, work: Path,
                           label: str) -> int:
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        tmp_path = Path(tmp)
        tdir = tmp_path / "tar"
        zdir = tmp_path / "zip"
        extract_tar(tar_path, tdir)
        extract_zip(zip_path, zdir)
        tmap = tree_map(tdir)
        zmap = tree_map(zdir)
        if tmap != zmap:
            only_t = sorted(set(tmap) - set(zmap))
            only_z = sorted(set(zmap) - set(tmap))
            print("ARCHIVE MISMATCH %s: tar-only=%s zip-only=%s" %
                  (label, only_t[:5], only_z[:5]), file=sys.stderr)
            return -1
        print("tar/zip consistent: %s (%d files)" % (label, len(tmap)))
        return len(tmap)


def write_checksums(dist: Path, files: list[Path]) -> Path:
    lines = []
    for path in sorted(files, key=lambda p: p.name):
        lines.append("%s  %s" % (sha256_file(path), path.name))
    manifest = dist / "SHA256SUMS"
    manifest.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print("wrote %s (%d entries)" % (manifest, len(lines)))
    return manifest


def verify_dist(dist: Path) -> int:
    manifest = dist / "SHA256SUMS"
    if not manifest.is_file():
        print("missing %s" % manifest, file=sys.stderr)
        return 1
    expected = {}
    for line in manifest.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        parts = line.split(None, 1)
        if len(parts) != 2 or len(parts[0]) != 64:
            print("malformed checksum line: %r" % line, file=sys.stderr)
            return 1
        expected[parts[1].strip()] = parts[0].lower()
    actual = {p.name for p in dist.iterdir()
              if p.is_file() and p.name != "SHA256SUMS"}
    missing = sorted(set(expected) - actual)
    unexpected = sorted(actual - set(expected))
    if missing:
        print("missing files: %s" % ", ".join(missing), file=sys.stderr)
        return 1
    if unexpected:
        print("unexpected files: %s" % ", ".join(unexpected), file=sys.stderr)
        return 1
    for name in sorted(expected):
        digest = sha256_file(dist / name)
        if digest != expected[name]:
            print("CHECKSUM MISMATCH %s: expected %s got %s" %
                  (name, expected[name], digest), file=sys.stderr)
            return 1
    print("OK: %d release files verified" % len(expected))
    return 0


def scan_tree(root: Path, label: str) -> int:
    """Check extracted files for forbidden entries, BOM/CRLF/non-UTF-8 text
    and forbidden local/internal literal references."""
    problems = []
    text_files = 0
    for path in sorted(root.rglob("*")):
        rel = path.relative_to(root).as_posix()
        parts = set(rel.split("/"))
        if parts & FORBIDDEN_ENTRY_PARTS:
            problems.append("%s: forbidden entry path %s" % (label, rel))
            continue
        if any(part.startswith(".") and part not in ALLOWED_HIDDEN
               for part in rel.split("/") if part):
            # Hidden files other than the allowed repository metadata are
            # suspicious; list them for review.
            if not rel.endswith(".gitkeep"):
                problems.append("%s: unexpected hidden entry %s" % (label, rel))
            continue
        if not path.is_file():
            continue
        if is_binary_file(path):
            continue
        raw = path.read_bytes()
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError:
            problems.append("%s: non-UTF-8 text file %s" % (label, rel))
            continue
        text_files += 1
        if raw.startswith(b"\xef\xbb\xbf"):
            problems.append("%s: UTF-8 BOM in %s" % (label, rel))
        if "\r\n" in text:
            problems.append("%s: CRLF line endings in %s" % (label, rel))
        for pattern, name in FORBIDDEN_TEXT:
            match = pattern.search(text)
            if match:
                line = text.count("\n", 0, match.start()) + 1
                problems.append("%s: forbidden literal %r at %s:%d" %
                                (label, name, rel, line))
    if problems:
        for problem in problems[:40]:
            print("SCAN FAIL " + problem, file=sys.stderr)
        print("SCAN %s: %d problem(s)" % (label, len(problems)), file=sys.stderr)
        return 1
    print("SCAN %s: OK (%d text files)" % (label, text_files))
    return 0


def check_source_entries(root: Path) -> int:
    problems = []
    for path in sorted(root.rglob("*")):
        rel = path.relative_to(root).as_posix()
        for part in rel.split("/")[:-1]:
            if part.startswith(".") and part not in (".github",):
                problems.append("unexpected directory %s" % rel)
        name = path.name
        if name.endswith((".pyc", ".pyo")) or _PYCACHE_TOKEN in rel:
            problems.append("cache entry %s" % rel)
        if name.startswith(".") and name not in (".gitignore", ".gitattributes",
                                                 ".github"):
            problems.append("unexpected hidden file %s" % rel)
        if rel.startswith(("build/", "dist/", "out/", "release-work/")):
            problems.append("build output in source archive: %s" % rel)
    if problems:
        for problem in problems[:30]:
            print("SOURCE ARCHIVE FAIL " + problem, file=sys.stderr)
        return 1
    print("source archive entries: OK")
    return 0


def package_install(prefix: Path, base: str, dist: Path, work: Path,
                    kind: str) -> list[Path]:
    files = archive_tree(prefix, base, dist)
    count = check_pair_consistency(files[0], files[1], work, base)
    if count < 0:
        raise SystemExit("archive consistency failed: %s" % base)
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        extract_zip(files[1], Path(tmp))
        names = set(tree_map(Path(tmp)))
        required = [REQUIRED_HEADER] + list(REQUIRED_CMAKE) + list(REQUIRED_DOCS) + ["SHA256SUMS"]
        missing = [name for name in required if name not in names]
        if kind == "static":
            if not any(name.startswith("lib/libquirewise_heif_static.")
                       for name in names):
                missing.append("lib/libquirewise_heif_static.*")
        else:
            if not any(name.startswith("bin/") and name.endswith(".dll")
                       for name in names) and not any(
                           name.startswith("lib/libquirewise_heif.so") for name in names):
                missing.append("shared runtime library")
            if os.name == "nt" and not any(
                    name.startswith("lib/libquirewise_heif.") and
                    name.endswith((".dll.a", ".lib")) for name in names):
                missing.append("shared import library")
        if missing:
            raise SystemExit("%s archive missing: %s" % (kind, missing))
    return files
