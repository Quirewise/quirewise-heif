#!/usr/bin/env python3
"""Generate or verify SHA256SUMS manifests for quirewise-heif releases.

Usage:
  python tools/sha256sums.py generate <directory>
  python tools/sha256sums.py verify <directory>

`generate` writes <directory>/SHA256SUMS listing every regular file below the
directory (relative paths with forward slashes, sorted) except SHA256SUMS
itself.  `verify` checks every listed file and also fails when the tree
contains files that are not listed.  Exit code 0 means verified; 1 means a
missing, unexpected or modified file; 2 means usage or I/O error.

Only the Python standard library is used.
"""
import hashlib
import os
import sys


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        while True:
            chunk = handle.read(1 << 20)
            if not chunk:
                break
            digest.update(chunk)
    return digest.hexdigest()


def collect(root):
    entries = []
    for directory, _, files in os.walk(root):
        for name in files:
            path = os.path.join(directory, name)
            relative = os.path.relpath(path, root).replace(os.sep, "/")
            if relative == "SHA256SUMS":
                continue
            entries.append((relative, path))
    entries.sort(key=lambda item: item[0])
    return entries


def generate(root):
    if not os.path.isdir(root):
        print("not a directory: %s" % root, file=sys.stderr)
        return 2
    entries = collect(root)
    lines = []
    for relative, path in entries:
        lines.append("%s  %s" % (sha256_file(path), relative))
    manifest = os.path.join(root, "SHA256SUMS")
    with open(manifest, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(lines) + ("\n" if lines else ""))
    print("generated %s: %d files" % (manifest, len(lines)))
    return 0


def parse_manifest(path):
    entries = []
    with open(path, "r", encoding="utf-8") as handle:
        for number, raw in enumerate(handle, start=1):
            line = raw.rstrip("\n").rstrip("\r")
            if not line:
                continue
            if len(line) < 67 or line[64:66] != "  ":
                raise ValueError("malformed line %d" % number)
            digest = line[:64]
            relative = line[66:]
            if len(digest) != 64 or any(c not in "0123456789abcdef" for c in digest):
                raise ValueError("malformed digest on line %d" % number)
            entries.append((digest, relative))
    return entries


def verify(root):
    manifest = os.path.join(root, "SHA256SUMS")
    if not os.path.isdir(root) or not os.path.isfile(manifest):
        print("missing manifest: %s" % manifest, file=sys.stderr)
        return 2
    try:
        entries = parse_manifest(manifest)
    except (OSError, ValueError) as error:
        print("cannot parse manifest: %s" % error, file=sys.stderr)
        return 2
    listed = set()
    bad = 0
    for digest, relative in entries:
        listed.add(relative)
        path = os.path.join(root, relative.replace("/", os.sep))
        if not os.path.isfile(path):
            print("MISSING  %s" % relative)
            bad += 1
            continue
        actual = sha256_file(path)
        if actual != digest:
            print("MISMATCH %s" % relative)
            bad += 1
    for relative, _ in collect(root):
        if relative not in listed:
            print("EXTRA    %s" % relative)
            bad += 1
    if bad:
        print("FAILED: %d problem(s) in %s" % (bad, root))
        return 1
    print("OK: %d files verified in %s" % (len(entries), root))
    return 0


def main(argv):
    if len(argv) != 3 or argv[1] not in ("generate", "verify"):
        print(__doc__, file=sys.stderr)
        return 2
    try:
        if argv[1] == "generate":
            return generate(argv[2])
        return verify(argv[2])
    except OSError as error:
        print("I/O error: %s" % error, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
