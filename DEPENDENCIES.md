# Dependencies

`quirewise-heif` depends on exactly two Quirewise codec libraries, consumed
through their installed public headers and CMake packages. It does not depend
on Quirewise Image, PDF, the SDK, the CLI, Core, Types, Conformance or local-only
internal material, and it contains no third-party codec, library, port,
generated table or font data.

## Codec dependencies

| Dependency (repository) | Version | CMake package / `find_package` | Imported targets | Public header | Revision built and tested |
|---|---|---|---|---|---|
| Quirewise AV1 (`quirewise-av1`) | 0.1.0 / ABI 1 | `QuirewiseAv1` | `Quirewise::av1` (static), `Quirewise::av1-shared` (shared) | `<quirewise/av1/av1.h>` | `7dd7eb14dbce2a5435adc53aaf8e4193e9b67f74` |
| Quirewise HEVC (`quirewise-hevc`; package also referred to as QuirewiseHevc) | 0.1.0 / ABI 1 | `quirewise-hevc` | `Quirewise::HevcStatic` (static), `Quirewise::Hevc` (shared) | `<quirewise/hevc/hevc.h>` | `a944ee126a9b3731a747c650b748d4020ea22aba` |

Notes:

- The AV1 dependency was first built against revision
  `2e54e62d85c0eee8752a928839599d59033f49b7`; after QuirewiseAv1's encoder split the
  dependency was rebuilt from `0356a626…` (public header unchanged) and the
  complete build/test/install/consumer verification was repeated.
- The HEVC dependency was verified against earlier revisions
  `934d1b17c9d7020fa6385fcd4f3678e1b3a250e0` and
  `b217453ebe62f43e67a763b3b7e4cecd2047df12`; the final release was built and
  verified against `a944ee126a9b3731a747c650b748d4020ea22aba` (public header
  unchanged; governance cleanups plus release packaging/fixtures in the
  dependency). Dependencies are built from committed `git archive` snapshots.
- `QuirewiseHeifConfig.cmake` calls `find_dependency(QuirewiseAv1 0.1 CONFIG)`
  and `find_dependency(quirewise-hevc 0.1 CONFIG)`. Consumers must be able to
  resolve both packages through `CMAKE_PREFIX_PATH` (for example one prefix
  containing all three packages, or a semicolon-separated list of prefixes).
- The static heif library links `Quirewise::av1` and `Quirewise::HevcStatic`
  (transitively propagated as link-only usage requirements). The shared heif
  library links `Quirewise::av1-shared` and `Quirewise::Hevc`, so
  `libquirewise_heif.dll` / `libquirewise_heif.so` imports the two dependency
  shared libraries at runtime (verified with `objdump -p` and a missing-DLL
  test).
- The public heif header includes only `<stddef.h>` and `<stdint.h>`.
  `<quirewise/av1/av1.h>` and `<quirewise/hevc/hevc.h>` are included only by
  the internal translation units that call the codecs.

## Runtime dependencies

| Dependency | Version | Notes |
|---|---|---|
| C11 standard library (`<stdint.h>`, `<stddef.h>`, `<stdlib.h>`, `<string.h>`) | ISO/IEC 9899:2011 | The only runtime dependency of the heif code itself. No network, filesystem, threading or global mutable state. |
| Quirewise AV1 0.1.0 | see above | AVIF ('av01') coding through `qwav1_*`; pure C11 + libc (libm on POSIX). |
| Quirewise HEVC 0.1.0 | see above | HEIC ('hvc1'/'hev1') coding through `qwhevc_*`; pure C11 + libc. |

The tests and example use `log10` for PSNR reporting (libm on POSIX only); the
library itself does not use libm.

## Build-time tools

| Tool | Minimum | Notes |
|---|---|---|
| CMake | 3.16 | Build, install and CMake package generation |
| C11 compiler | GCC 15.2 (tested locally, MinGW-w64); MSVC 2022 / Linux GCC in CI | `-Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wold-style-definition`; `-Werror` is available via `QUIREWISE_HEIF_WARNINGS_AS_ERRORS=ON` |
| Ninja | any | Used locally; any CMake generator works |
| Python | 3.8+ | `tools/sha256sums.py` (checksums), `tools/make_release.py` (release packaging/verification), `tools/make_fixtures.py` (fixture regeneration); tests are pure C and do not invoke Python. |
| Git | any | Required by `tools/make_release.py` for the source archive (`git archive HEAD`, clean tree) |
| objdump | binutils | Optional: used by `tools/verify-install.ps1` and `tools/make_release.py verify` to inspect imports |

Release artifacts (six classes: source, static, shared, public headers,
CMake package, `SHA256SUMS`) are produced by `tools/make_release.py`; see
README "Release packaging and checksums" and the commands' `--help`.

## Test fixtures

`tests/data/` contains binary fixtures only; they are data, not linked into
the libraries, and no third-party code is compiled or executed by the test
suite.

- `known/` — 12 AVIF and 2 HEIC samples copied from `quirewise-image`
  (`2a3c34121142dd0a7f355fdda22af525e07bc408`) with their reference RGB24 and
  native YUV files; the HEIC samples originated from libheif/x265, the AVIF
  samples from libaom, rav1e and SVT-AV1. See `tests/data/SOURCES.md`.
- `ci/image/` — the two mapped corpus entries (`avif_plain_32x24.avif`,
  `heic_intra_32x24.heic`), byte-identical to the Image fixtures, CC0-1.0.
- `synthetic/` — containers hand-built by `tools/make_fixtures.py`: multi-item
  (primary/thumbnail/auxiliary/Exif), grid/overlay derived items, syntax
  variants (pitm v1, infe v3, iinf v1, iloc v2 with base_offset, iref v1,
  ipma v1 flags 1), `idat`, multi-extent, unknown non-essential property and
  orientation/clean-aperture fixtures with independently computed expected
  RGB and YUV.
- `negative/` — 58 malformed, truncated, out-of-range, unsupported and
  boundary containers derived from the fixtures or repacked from independent
  libaom/x265 samples. Expected status codes are listed in
  `tests/data/SOURCES.md` and encoded in `tests/test_negative.c`.

Provenance, licences and SHA-256 values are in `tests/data/SOURCES.md` and
`tests/data/SHA256SUMS`.

## Included standards

The container layouts follow ISO/IEC 14496-12 (ISOBMFF) and ISO/IEC 23008-12
(HEIF); the AVIF container configuration follows the AV1 Image File Format
specification and its MIAF profile. Only box type codes and constant values
defined by those public specifications are embedded. No external project's
source code, tables or generated data are included.
