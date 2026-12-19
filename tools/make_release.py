#!/usr/bin/env python3
"""Build and verify a local quirewise-heif release.

Release classes (D09):
  1. source archive      quirewise-heif-<ver>-src.tar.gz / .zip
  2. static archive      quirewise-heif-<ver>-<platform>-static.tar.gz / .zip
  3. shared archive      quirewise-heif-<ver>-<platform>-shared.tar.gz / .zip
  4. public headers      quirewise-heif-<ver>-headers.tar.gz / .zip
  5. CMake package       quirewise-heif-<ver>-cmake.tar.gz / .zip
  6. checksums           SHA256SUMS

The static and shared archives each contain a complete install prefix
(include/, lib/, bin/, share/, plus the prefix's own SHA256SUMS).  The headers
archive contains only include/quirewise/heif/heif.h; the cmake archive contains
only lib/cmake/QuirewiseHeif/.  Every tar.gz/zip pair carries the same files
and bytes and archives are written deterministically (fixed mtime, sorted
entries).  The source archive is produced with `git archive HEAD` and requires
a clean working tree.

`build` configures, builds and runs CTest for both the static-only and
shared-only configurations, installs them, creates the six release classes
and writes dist/SHA256SUMS.

`verify` checks the dist manifest, rejects a one-byte-tampered copy, checks
tar/zip pair consistency and inner prefix manifests, scans every extracted
archive for forbidden local/internal references, build/cache artifacts and
line-ending/encoding problems, rebuilds the source archive in an empty
directory and runs CTest, builds and runs the minimal consumer against the
extracted static and shared archives (including proving the real dynamic
dependency on the dependency libraries), and checks the produced binaries'
imports when objdump is available.

Usage:
  python tools/make_release.py build --work <dir> --dist <dir> --deps <prefix>
      [--generator Ninja] [--cc gcc]
  python tools/make_release.py build --work <dir> --dist <dir>
      --av1-dir <source> --hevc-dir <source>
  python tools/make_release.py verify --dist <dir> --deps <prefix>
      [--work <dir>] [--generator Ninja] [--cc gcc]

Only the Python standard library, CMake, a C11 compiler, Git and Ninja (or a
platform generator) are needed.  The dependency packages QuirewiseAv1 and
quirewise-hevc must either be installed in --deps or built from --av1-dir and
--hevc-dir.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True

from release_common import (
    CMAKE_DIR,
    PACKAGE,
    REQUIRED_CMAKE,
    REQUIRED_HEADER,
    archive_tree,
    check_pair_consistency,
    check_source_entries,
    clean_env,
    extract_tar,
    extract_zip,
    find_first,
    find_program,
    normalize_tree_lf,
    package_install,
    platform_tag,
    read_version,
    run,
    runtime_env,
    scan_tree,
    sha256_file,
    tree_map,
    verify_dist,
    write_checksums,
)

REPO = Path(__file__).resolve().parent.parent


# Dependency handling and builds
# ---------------------------------------------------------------------------


def resolve_deps(args, work: Path):
    if args.deps:
        deps = Path(args.deps).resolve()
        for rel in ("lib/cmake/QuirewiseAv1/QuirewiseAv1Config.cmake",
                    "lib/cmake/quirewise-hevc/quirewise-hevc-config.cmake"):
            if not (deps / rel).is_file():
                raise SystemExit("dependency prefix is missing %s" % (deps / rel))
        return deps
    if not (args.av1_dir and args.hevc_dir):
        raise SystemExit("provide --deps, or both --av1-dir and --hevc-dir")
    av1 = Path(args.av1_dir).resolve()
    hevc = Path(args.hevc_dir).resolve()
    for src, name in ((av1, "quirewise-av1"), (hevc, "quirewise-hevc")):
        if not (src / "CMakeLists.txt").is_file():
            raise SystemExit("not a source directory (%s): %s" % (name, src))
    deps = work / "deps"
    for name, src in (("av1", av1), ("hevc", hevc)):
        bdir = work / ("deps-build-" + name)
        run(["cmake", "-S", src, "-B", bdir, "-DCMAKE_BUILD_TYPE=Release",
             "-DBUILD_TESTING=OFF"] + gen_cc_args(args))
        run(["cmake", "--build", bdir] + config_args("Release"))
        run(["cmake", "--install", bdir, "--config", "Release", "--prefix", deps])
    return deps


def gen_cc_args(args):
    extra = []
    if getattr(args, "generator", ""):
        extra += ["-G", args.generator]
    if getattr(args, "cc", ""):
        extra += ["-DCMAKE_C_COMPILER=" + args.cc]
    return extra


def config_args(config):
    return ["--config", config] if config else []


def configure_heif(repo: Path, build_dir: Path, deps: Path, static_on: bool,
                   shared_on: bool, args, testing: bool = True, source: Path = None):
    configure = ["cmake", "-S", source or repo, "-B", build_dir,
                 "-DCMAKE_BUILD_TYPE=Release",
                 "-DCMAKE_PREFIX_PATH=" + str(deps),
                 "-DQUIREWISE_HEIF_BUILD_STATIC=" + ("ON" if static_on else "OFF"),
                 "-DQUIREWISE_HEIF_BUILD_SHARED=" + ("ON" if shared_on else "OFF"),
                 "-DQUIREWISE_HEIF_WARNINGS_AS_ERRORS=ON",
                 "-DBUILD_TESTING=" + ("ON" if testing else "OFF")]
    configure += gen_cc_args(args)
    run(configure)


def build_and_test(repo: Path, build_dir: Path, deps: Path, kind: str,
                   args, test_env_extra=None):
    configure_heif(repo, build_dir, deps, kind == "static", kind == "shared", args)
    run(["cmake", "--build", build_dir])
    env = runtime_env(test_env_extra) if test_env_extra else None
    run(["ctest", "--test-dir", build_dir, "--output-on-failure"], env=env)


# ---------------------------------------------------------------------------
# Build command
# ---------------------------------------------------------------------------


def build(args) -> int:
    repo = Path(args.repo).resolve()
    work = Path(args.work).resolve()
    dist = Path(args.dist).resolve()
    version = read_version(repo)
    tag = platform_tag()
    git = shutil.which("git")
    if not (repo / ".git").exists() or not git:
        raise SystemExit("source archive requires a git checkout and git on PATH")
    status = subprocess.run([git, "-C", str(repo), "status", "--porcelain"],
                            capture_output=True, text=True, check=True)
    if status.stdout.strip() and not args.allow_dirty:
        raise SystemExit("working tree is dirty; commit before packaging "
                         "(or pass --allow-dirty for a local draft)")
    commit = subprocess.run([git, "-C", str(repo), "rev-parse", "HEAD"],
                            capture_output=True, text=True,
                            check=True).stdout.strip()
    print("release %s %s (%s), commit %s" % (PACKAGE, version, tag, commit))

    if args.deps and Path(args.deps).resolve().is_relative_to(work):
        raise SystemExit("--deps must be outside --work (the work directory is rebuilt)")
    for path in (work, dist):
        if path.exists():
            shutil.rmtree(path)
        path.mkdir(parents=True)

    deps = resolve_deps(args, work)

    # 1. Source archives (tracked files only).
    src_tar = dist / ("%s-%s-src.tar.gz" % (PACKAGE, version))
    src_zip = dist / ("%s-%s-src.zip" % (PACKAGE, version))
    prefix = "%s-%s/" % (PACKAGE, version)
    run([git, "-C", str(repo), "archive", "--format=tar.gz", "--prefix=" + prefix,
         "-o", src_tar, "HEAD"])
    run([git, "-C", str(repo), "archive", "--format=zip", "--prefix=" + prefix,
         "-o", src_zip, "HEAD"])
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        tdir = Path(tmp) / "tar"
        zdir = Path(tmp) / "zip"
        extract_tar(src_tar, tdir)
        extract_zip(src_zip, zdir)
        tmap = tree_map(tdir)
        zmap = tree_map(zdir)
        if tmap != zmap:
            raise SystemExit("source tar/zip mismatch")
        print("source tar/zip consistent: %d files" % len(tmap))
        root = tdir / ("%s-%s" % (PACKAGE, version))
        if check_source_entries(root) != 0 or scan_tree(root, "source") != 0:
            raise SystemExit("source archive checks failed")

    # 2/3. Static and shared builds, tests, installs and archives.
    for kind in ("static", "shared"):
        bdir = work / ("build-" + kind)
        idir = work / ("install-" + kind)
        test_env = None
        if kind == "shared":
            test_env = [bdir / "bin", deps / "bin", bdir / "lib", deps / "lib"]
        build_and_test(repo, bdir, deps, kind, args, test_env)
        run(["cmake", "--install", bdir, "--config", "Release", "--prefix", idir])
        normalized = normalize_tree_lf(idir)
        if normalized:
            print("normalized %d installed text file(s) to UTF-8 + LF" % normalized)
        run([sys.executable, str(repo / "tools" / "sha256sums.py"), "generate", str(idir)])
        run([sys.executable, str(repo / "tools" / "sha256sums.py"), "verify", str(idir)])
        base = "%s-%s-%s-%s" % (PACKAGE, version, tag, kind)
        package_install(idir, base, dist, work, kind)

    # 4. Public headers archive: only the installed public header.
    headers_src = work / "install-static" / "include"
    headers_base = "%s-%s-headers" % (PACKAGE, version)
    header_files = archive_tree(headers_src, headers_base, dist,
                                root_prefix="include/")
    check_pair_consistency(header_files[0], header_files[1], work, headers_base)
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        extract_zip(header_files[1], Path(tmp))
        names = set(tree_map(Path(tmp)))
        if names != {REQUIRED_HEADER}:
            raise SystemExit("headers archive unexpected content: %s" % sorted(names))

    # 5. CMake package archive: only lib/cmake/QuirewiseHeif/.
    cmake_src = work / "install-static" / CMAKE_DIR
    cmake_base = "%s-%s-cmake" % (PACKAGE, version)
    cmake_files = archive_tree(cmake_src, cmake_base, dist,
                               root_prefix=CMAKE_DIR + "/")
    check_pair_consistency(cmake_files[0], cmake_files[1], work, cmake_base)
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        extract_zip(cmake_files[1], Path(tmp))
        names = set(tree_map(Path(tmp)))
        missing = [name for name in REQUIRED_CMAKE if name not in names]
        if missing:
            raise SystemExit("cmake archive missing: %s" % missing)

    # 6. Top-level checksums.
    release_files = [p for p in sorted(dist.iterdir()) if p.is_file()]
    write_checksums(dist, release_files)
    code = verify_dist(dist)
    if code != 0:
        return code
    print("release build complete: %s (%d files + SHA256SUMS)" %
          (dist, len(release_files)))
    return 0


# ---------------------------------------------------------------------------
# Verify command
# ---------------------------------------------------------------------------


def build_consumer(src_root: Path, prefix: Path, deps: Path, work: Path,
                   args, kind: str):
    consumer_src = src_root / "tests" / "consumer"
    if not (consumer_src / "CMakeLists.txt").is_file():
        raise SystemExit("source archive has no tests/consumer")
    bdir = work / ("verify-consumer-" + kind)
    target = "Quirewise::HeifStatic" if kind == "static" else "Quirewise::Heif"
    configure = ["cmake", "-S", consumer_src, "-B", bdir,
                 "-DCMAKE_BUILD_TYPE=Release",
                 "-DCMAKE_PREFIX_PATH=%s;%s" % (prefix, deps),
                 "-DQWHEIF_CONSUMER_TARGET=" + target,
                 "-DQWHEIF_CONSUMER_MODE=" + kind]
    configure += gen_cc_args(args)
    run(configure)
    run(["cmake", "--build", bdir])
    exe = find_program(bdir, "qwheif_consumer")
    if not exe:
        raise SystemExit("consumer executable not found under %s" % bdir)
    return exe


def verify(args) -> int:
    dist = Path(args.dist).resolve()
    work = Path(args.work).resolve() if args.work else dist.parent / "verify-work"
    deps = resolve_deps(args, work)
    version = read_version(REPO)
    tag = platform_tag()
    work.mkdir(parents=True, exist_ok=True)
    failures = []

    def check(label, code):
        if code != 0:
            failures.append(label)
        return code == 0

    # 1. Dist manifest and tamper rejection.
    if not check("dist checksums verify", verify_dist(dist)):
        print("VERIFY FAILED: dist manifest", file=sys.stderr)
        return 1
    tamper = work / "tamper-dist"
    if tamper.exists():
        shutil.rmtree(tamper)
    shutil.copytree(dist, tamper)
    victim = next((p for p in sorted(tamper.iterdir())
                   if p.name.endswith("-static.tar.gz")), None)
    if victim is None:
        raise SystemExit("no static archive in dist for tamper test")
    blob = bytearray(victim.read_bytes())
    blob[len(blob) // 2] ^= 0x01
    victim.write_bytes(bytes(blob))
    tamper_code, _ = run([sys.executable, str(Path(__file__)),
                          "verify-tamper-only", "--dist", str(tamper)],
                         check=False, capture=True)
    if tamper_code == 0:
        failures.append("tamper rejection")
        print("VERIFY FAIL FAIL: tampered dist was accepted", file=sys.stderr)
    else:
        print("tamper rejected: exit=%d (expected non-zero)" % tamper_code)
    shutil.rmtree(tamper)

    # 2. Extract every archive and check pairs, inner manifests, contents.
    src_tar = dist / ("%s-%s-src.tar.gz" % (PACKAGE, version))
    static_tar = dist / ("%s-%s-%s-static.tar.gz" % (PACKAGE, version, tag))
    shared_tar = dist / ("%s-%s-%s-shared.tar.gz" % (PACKAGE, version, tag))
    headers_tar = dist / ("%s-%s-headers.tar.gz" % (PACKAGE, version))
    cmake_tar = dist / ("%s-%s-cmake.tar.gz" % (PACKAGE, version))
    for tar_path, zip_path, label in (
            (src_tar, src_tar.with_suffix("").with_suffix(".zip"), "src"),
            (static_tar, static_tar.with_suffix("").with_suffix(".zip"), "static"),
            (shared_tar, shared_tar.with_suffix("").with_suffix(".zip"), "shared"),
            (headers_tar, headers_tar.with_suffix("").with_suffix(".zip"), "headers"),
            (cmake_tar, cmake_tar.with_suffix("").with_suffix(".zip"), "cmake")):
        if not tar_path.is_file() or not zip_path.is_file():
            raise SystemExit("missing release archive pair: %s" % label)
        count = check_pair_consistency(tar_path, zip_path, work, label)
        if count < 0:
            failures.append("pair consistency " + label)
            return 1

    src_root_dir = work / "verify-src"
    static_prefix = work / "verify-static"
    shared_prefix = work / "verify-shared"
    headers_dir = work / "verify-headers"
    cmake_dir = work / "verify-cmake"
    for target in (src_root_dir, static_prefix, shared_prefix, headers_dir, cmake_dir):
        if target.exists():
            shutil.rmtree(target)
    extract_tar(src_tar, src_root_dir)
    extract_tar(static_tar, static_prefix)
    extract_tar(shared_tar, shared_prefix)
    extract_tar(headers_tar, headers_dir)
    extract_tar(cmake_tar, cmake_dir)

    src_root = src_root_dir / ("%s-%s" % (PACKAGE, version))
    for label, root in (("source", src_root), ("static", static_prefix),
                        ("shared", shared_prefix), ("headers", headers_dir),
                        ("cmake", cmake_dir)):
        if not check("scan " + label, scan_tree(root, label)):
            return 1
    if not check("source entries", check_source_entries(src_root)):
        return 1
    for prefix in (static_prefix, shared_prefix):
        if not check("inner manifest " + prefix.name,
                     run([sys.executable, str(REPO / "tools" / "sha256sums.py"),
                          "verify", str(prefix)], check=False)):
            return 1
    # Headers / cmake archives must contain exactly the expected files.
    header_names = set(tree_map(headers_dir))
    if header_names != {REQUIRED_HEADER}:
        failures.append("headers content")
        print("VERIFY FAIL: headers archive content %s" % sorted(header_names),
              file=sys.stderr)
    cmake_names = set(tree_map(cmake_dir))
    if not set(REQUIRED_CMAKE) <= cmake_names:
        failures.append("cmake content")
        print("VERIFY FAIL: cmake archive missing %s" %
              sorted(set(REQUIRED_CMAKE) - cmake_names), file=sys.stderr)

    # 3. Rebuild the source archive in an empty directory and run CTest.
    src_build = work / "verify-src-build"
    if src_build.exists():
        shutil.rmtree(src_build)
    if not check("source fixture manifest",
                 run([sys.executable, str(REPO / "tools" / "sha256sums.py"),
                      "verify", str(src_root / "tests" / "data")],
                     check=False)):
        return 1
    configure_heif(REPO, src_build, deps, True, True, args, testing=True,
                   source=src_root)
    if not check("source rebuild build", run(["cmake", "--build", src_build],
                                             check=False)):
        return 1
    if not check("source rebuild ctest",
                 run(["ctest", "--test-dir", src_build, "--output-on-failure"],
                     check=False)):
        return 1
    print("source archive rebuild + CTest: OK")

    # 4. Minimal consumers from the extracted archives, using the consumer
    #    source from the extracted source archive.
    fixtures = [str(src_root / "tests" / "data" / "known" / "avif_plain_32x24.avif"),
                str(src_root / "tests" / "data" / "known" / "heic_intra_32x24.heic")]
    static_exe = build_consumer(src_root, static_prefix, deps, work, args, "static")
    if not check("static consumer run",
                 run([str(static_exe)] + fixtures, env=clean_env(), check=False)):
        return 1
    print("static consumer from release archive: OK")
    shared_exe = build_consumer(src_root, shared_prefix, deps, work, args, "shared")
    shared_env = runtime_env([shared_prefix / "bin", deps / "bin",
                              shared_prefix / "lib", deps / "lib"])
    if not check("shared consumer run",
                 run([str(shared_exe)] + fixtures, env=shared_env, check=False)):
        return 1
    print("shared consumer from release archive: OK")
    no_deps_env = runtime_env([shared_prefix / "bin", shared_prefix / "lib"])
    missing_code = run([str(shared_exe)] + fixtures, env=no_deps_env,
                       check=False, capture=True)[0]
    if missing_code == 0:
        failures.append("missing dependency DLLs not detected")
        print("VERIFY FAIL: shared consumer ran without dependency DLLs",
              file=sys.stderr)
    else:
        print("shared consumer without dependency DLLs: exit=%d (expected non-zero; "
              "0x%08X)" % (missing_code, missing_code & 0xFFFFFFFF))

    # 5. Import inspection when objdump is available.
    objdump = shutil.which("objdump")
    if objdump:
        static_imports = subprocess.run([objdump, "-p", str(static_exe)],
                                        capture_output=True, text=True).stdout
        shared_imports = subprocess.run([objdump, "-p", str(shared_exe)],
                                        capture_output=True, text=True).stdout
        if "quirewise_heif" in static_imports or "quirewise-av1" in static_imports \
                or "quirewise_hevc" in static_imports:
            failures.append("static consumer imports")
            print("VERIFY FAIL: static consumer imports a Quirewise DLL", file=sys.stderr)
        heif_dll = find_first(shared_prefix, lambda n: "heif.dll" in n or
                              "heif.so" in n)
        if heif_dll:
            dll_imports = subprocess.run([objdump, "-p", str(heif_dll)],
                                         capture_output=True, text=True).stdout
            for needed in ("av1", "hevc"):
                if needed not in dll_imports:
                    failures.append("heif DLL import " + needed)
                    print("VERIFY FAIL: heif DLL does not import %s" % needed,
                          file=sys.stderr)
            print("imports: OK (static=system only; heif DLL reaches av1+hevc)")
        else:
            print("import inspection: shared runtime library not located; skipped")
    else:
        print("import inspection: objdump not on PATH; skipped")

    if failures:
        print("VERIFY FAILED: %s" % ", ".join(failures), file=sys.stderr)
        return 1
    print("release verify: OK (%d classes)" % 6)
    return 0


def verify_tamper_only(args) -> int:
    return verify_dist(Path(args.dist).resolve())


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="command", required=True)

    def common(parser):
        parser.add_argument("--deps", default="",
                            help="installed QuirewiseAv1 + quirewise-hevc prefix")
        parser.add_argument("--av1-dir", default="",
                            help="quirewise-av1 source directory (builds deps)")
        parser.add_argument("--hevc-dir", default="",
                            help="quirewise-hevc source directory (builds deps)")
        parser.add_argument("--generator", default="Ninja")
        parser.add_argument("--cc", default="gcc")

    b = sub.add_parser("build", help="build, test, package and checksum")
    b.add_argument("--repo", default=str(REPO))
    b.add_argument("--work", required=True)
    b.add_argument("--dist", required=True)
    b.add_argument("--allow-dirty", action="store_true")
    common(b)

    v = sub.add_parser("verify", help="verify a release directory")
    v.add_argument("--dist", required=True)
    v.add_argument("--work", default="")
    common(v)

    t = sub.add_parser("verify-tamper-only", help=argparse.SUPPRESS)
    t.add_argument("--dist", required=True)

    args = ap.parse_args(argv)
    if args.command == "verify":
        return verify(args)
    if args.command == "verify-tamper-only":
        return verify_tamper_only(args)
    return build(args)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
