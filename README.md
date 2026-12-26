# quirewise-heif

Standalone HEIF/ISOBMFF container library with AVIF and HEIC image entry
points for Quirewise: a pure C11 library with a public C API, container
reader/writer, item properties and references, orientation transforms, static
and shared libraries, an installable CMake package, direct-call examples,
reproducible tests and release checksums.

AVIF items (`av01`) are coded through the public **Quirewise AV1** API
(`QuirewiseAv1`) and HEIC items (`hvc1`/`hev1`) through the public **Quirewise
HEVC** API (`quirewise-hevc`). The library never depends on Quirewise Image,
PDF, the SDK, the CLI or local-only internal material, and contains no
third-party codec, library, port or generated table.

- Version: **0.1.0** · ABI: **1**
- License: Apache-2.0 (see [LICENSE](LICENSE))
- Dependencies: [DEPENDENCIES.md](DEPENDENCIES.md) — `QuirewiseAv1` 0.1 and
  `quirewise-hevc` 0.1, plus C11 libc
- Capability matrix and extension list:
  [docs/CAPABILITY-MATRIX.md](docs/CAPABILITY-MATRIX.md)
- Provenance and old-tree mapping: [docs/PROVENANCE.md](docs/PROVENANCE.md)

## Scope (0.1.0)

| Area | Supported in 0.1.0 |
|---|---|
| Container read | `ftyp`, `meta`, `hdlr`, `pitm` (v0/v1), `iloc` (v0/v1/v2; construction method 0 and 1; 4/8-byte fields; `base_offset`; multiple extents), `iinf`/`infe` (v0/v1; v2/v3), `iref` (v0/v1; `thmb`, `auxl`, `cdsc`, `dimg`, arbitrary types validated), `iprp`/`ipco`/`ipma` (v0/v1; 7/15-bit indices, essential bit), `idat`, `mdat`, and the properties below |
| Container write | Single-image AVIF (`ftyp avif`, `av01` item) and HEIC (`ftyp heic`, `hvc1` item) with `hdlr`, `pitm`, `iloc`, `iinf`, `iprp` (`ispe`, `pixi`, `colr` nclx, `av1C`/`hvcC`, optional `clap`/`irot`/`imir`), `mdat` |
| Items | Primary item, additional image items (decode by item id), thumbnail (`thmb`) and auxiliary (`auxl`) references, Exif/mime items exposed as raw payload/items; derived items (`grid`, `iovl`) are parsed and rejected at decode; alpha auxiliary compositing is not implemented |
| Properties | `ispe`, `pixi` (1–4 channels; 8-bit only), `colr` (`nclx`, `prof`/`rICC` exposure), `av1C`, `hvcC`, `irot`, `imir`, `clap`, `auxC`, `pasp`; `clli`/`mdcv`/`lsel` recognised and ignored |
| Transforms | `clap`, `irot` (0/90/180/270 CCW), `imir` (axis 0 left-right, axis 1 top-bottom), applied in `ipma` association order (writer emits MIAF order `clap` → `irot` → `imir`); integral clean apertures, including odd HEIC apertures over an even coded picture for RGB output; planar 4:2:0 still needs even crop geometry |
| AVIF decode | 8-bit still images, single tile, intra key frame, profile 0 (4:2:0) and profile 1 (4:4:4), matrix 0/2/6, full/limited range, identity GBR; RGB24 or planar YUV8 output |
| AVIF encode | 8-bit still, single tile: lossless `qindex=0` (4:4:4 identity, bit-exact RGB round trip) and lossy `qindex` 1–255 (4:2:0 full-range BT.601, DC prediction + DCT) |
| HEIC decode | 8-bit 4:2:0 intra, single IDR slice, WPP entry points; RGB24 (fixed BT.601 limited) or planar YUV420 output |
| HEIC encode | 8-bit 4:2:0 intra, QP 0–51, single IDR slice; coded dimensions even and ≥ 8; HEIC `clap` accepts odd visible sizes over that coded canvas (callers such as Image pad an odd/small picture); lossy only |
| Not supported | 10/12-bit, 4:2:2, HEVC 4:4:4/monochrome, AV1 profile 2/monochrome/multi-tile/superres/inter, HEVC inter/multi-slice/tiles, animated sequences/tracks, alpha compositing, grid/overlay/identity derived images, ICC application, fractional clean aperture, HEIC lossless |

Unsupported input is never silently accepted: each rejection has a documented
status code. `docs/CAPABILITY-MATRIX.md` lists every capability with its
five-state status, evidence and the full extension list.

## Public API

Header: `include/quirewise/heif/heif.h` (the only header consumers include).

- Identity: `qwheif_version_string`, `qwheif_version_number`,
  `qwheif_abi_version`, `qwheif_status_string`.
- Container: `qwheif_probe`, `qwheif_file_init/free`, `qwheif_parse`,
  `qwheif_primary_item`, `qwheif_find_item`, reference access
  (`qwheif_reference_count/at/target`, `qwheif_thumbnail_item`,
  `qwheif_auxiliary_item`), `qwheif_item_copy_payload`, `qwheif_free`.
- Decode: `qwheif_decode` (dispatch by primary item type), `qwheif_decode_avif`,
  `qwheif_decode_heic`, `qwheif_decode_item` (specific item id),
  `qwheif_decode_options_init`, `qwheif_image_free`.
- Encode: `qwheif_encode`, `qwheif_encode_avif`, `qwheif_encode_heic`,
  `qwheif_encode_options_init`.

Key types: `QwHeifFile` (borrows the input buffer; owned arrays released with
`qwheif_file_free`), `QwHeifItem` (properties, extents, transform order,
codec metadata), `QwHeifDecodedImage` (RGB24 or planar YUV8), options
structures with `struct_size` forward-compatibility.

Error/ownership contract (details in the header):

- output parameters are cleared before work starts and stay empty on failure;
- every returned buffer is library-owned and released with the matching free
  function (`qwheif_free`, `qwheif_image_free`, `qwheif_file_free`);
- `struct_size` may be 0 or the current size; a smaller non-zero value is
  rejected, a larger one is accepted;
- no global mutable state; independent inputs may be processed concurrently;
- status codes: `OK=0`, `INVALID_ARGUMENT=-1`, `OUT_OF_MEMORY=-2`,
  `MALFORMED=-3`, `TRUNCATED=-4`, `NO_PRIMARY=-5`, `INVALID_REFERENCE=-6`,
  `MISSING_PROPERTY=-7`, `INVALID_PROPERTY=-8`, `UNSUPPORTED_ITEM=-9`,
  `UNSUPPORTED_BIT_DEPTH=-10`, `UNSUPPORTED_CODEC=-11`, `LIMIT_EXCEEDED=-12`,
  `BUFFER_TOO_SMALL=-13`, `INTERNAL=-14`.

### Direct-call example

`examples/example_roundtrip.c` uses only the public header. It builds a
synthetic 32×24 RGB image, encodes it as lossless AVIF and as HEIC QP 26,
decodes both containers and reports PSNR; optional arguments write the two
containers to disk:

```c
QwHeifEncodeOptions options;
uint8_t *container = NULL;
size_t container_size = 0;
qwheif_encode_options_init(&options);
options.quality = 0; /* lossless AVIF */
qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &container, &container_size);

QwHeifDecodedImage image;
qwheif_decode_avif(container, container_size, NULL, &image);
/* use image.rgb / image.width / image.height */
qwheif_image_free(&image);
qwheif_free(container);
```

## Dependencies and build

Requirements: CMake ≥ 3.16, a C11 compiler, and installed CMake packages for
`QuirewiseAv1` 0.1 and `quirewise-hevc` 0.1 (see [DEPENDENCIES.md](DEPENDENCIES.md)
for revisions and targets).

```sh
# 1. Build and install the two dependencies from their source checkouts
#    (<av1-source> = quirewise-av1 checkout, <hevc-source> = quirewise-hevc checkout)
cmake -S <av1-source>  -B deps-build/av1  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build deps-build/av1 && cmake --install deps-build/av1 --prefix deps
cmake -S <hevc-source> -B deps-build/hevc -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build deps-build/hevc && cmake --install deps-build/hevc --prefix deps

# 2. Configure, build and test quirewise-heif
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="$PWD/deps" \
      -DBUILD_TESTING=ON -DQUIREWISE_HEIF_WARNINGS_AS_ERRORS=ON
cmake --build build
ctest --test-dir build --output-on-failure

# 3. Install (static-only and shared-only prefixes are both supported)
cmake --install build --prefix prefix
```

Options: `QUIREWISE_HEIF_BUILD_STATIC` (ON), `QUIREWISE_HEIF_BUILD_SHARED`
(ON), `QUIREWISE_HEIF_BUILD_EXAMPLES` (ON), `QUIREWISE_HEIF_BUILD_TESTS` (ON),
`QUIREWISE_HEIF_WARNINGS_AS_ERRORS` (OFF; CI and release verification enable
it).

### Installed artifacts

- `include/quirewise/heif/heif.h` (public header only; no internal headers);
- `lib/libquirewise_heif_static.a` (static) or
  `bin/libquirewise_heif.dll` + `lib/libquirewise_heif.dll.a` (shared; MSVC
  names `quirewise_heif.dll` / `quirewise_heif.lib`);
- `lib/cmake/QuirewiseHeif/QuirewiseHeifConfig.cmake`,
  `QuirewiseHeifConfigVersion.cmake`, `QuirewiseHeifTargets*.cmake` exporting
  `Quirewise::HeifStatic` and `Quirewise::Heif`;
- `share/doc/quirewise-heif/` (README, LICENSE, DEPENDENCIES,
  THIRD_PARTY_NOTICES, CAPABILITY-MATRIX, PROVENANCE);
- `SHA256SUMS` (generated by `tools/sha256sums.py`).

### Consuming the installed package

```cmake
find_package(QuirewiseHeif 0.1 CONFIG REQUIRED)   # also finds QuirewiseAv1 and quirewise-hevc
target_link_libraries(app PRIVATE Quirewise::HeifStatic)  # or Quirewise::Heif
```

```sh
# CMAKE_PREFIX_PATH must reach the heif prefix and both dependency prefixes
cmake -S tests/consumer -B consumer-static \
      -DCMAKE_PREFIX_PATH="prefix-static;$PWD/deps" \
      -DQWHEIF_CONSUMER_TARGET=Quirewise::HeifStatic -DQWHEIF_CONSUMER_MODE=static
cmake --build consumer-static
./consumer-static/qwheif_consumer tests/data/known/avif_plain_32x24.avif \
    tests/data/known/heic_intra_32x24.heic
```

The consumer (`tests/consumer/`) includes only `quirewise/heif/heif.h` and
links only through the imported target. Static consumers need no Quirewise
DLLs; shared consumers must be able to load `libquirewise_heif` plus the
dependency DLLs (`libquirewise-av1`, `libquirewise_hevc`), e.g. by adding the
three `bin` directories to `PATH` / `LD_LIBRARY_PATH`.

## Verification

CTest groups (all exit 0):

| Group | Focus |
|---|---|
| `heif_api` | identity/ABI, probe, parse contract, option struct sizes and validation, limits, free/clearing contracts, encode argument validation |
| `heif_container` | known fixture structure, references, multi-item AVIF/HEIC, grid/overlay, syntax variants (pitm v1/infe v3/iinf v1/iloc v2+base_offset/iref v1/ipma v1), `idat`, multi-extent, unknown properties, transform property order |
| `heif_known` | 12 independent AVIF + 2 HEIC samples + corpus: RGB24 byte-identical to Image reference, native YUV byte-identical to ffmpeg reference, metadata, explicit entry points, wrong-engine rejection |
| `heif_roundtrip` | AVIF lossless (bit-exact RGB/YUV, 6 sizes) and lossy; HEIC QP 10/26/40 across 8 cases; registered PSNR/max-error bounds; determinism; defaults; quality boundaries; HEIC QP 0 is lossy |
| `heif_orientation` | 15 hand-built orientation/clap fixtures with independently computed RGB and YUV (AVIF 4:4:4 and HEIC 4:2:0), `ignore_transforms`, encode-side 9 transform combinations for both formats |
| `heif_negative` | 58 malformed/truncated/out-of-range/unsupported fixtures with expected probe/parse/decode status and cleared-output checks |

Additional release verification (not part of CTest):

```sh
python tools/sha256sums.py generate tests/data
python tools/sha256sums.py verify tests/data
powershell -NoProfile -ExecutionPolicy Bypass -File tools/verify-install.ps1 `
    -WorkDir <work-dir> -Av1Dir <av1-source> -HevcDir <hevc-source>
# or reuse an installed dependency prefix:
powershell -NoProfile -ExecutionPolicy Bypass -File tools/verify-install.ps1 `
    -WorkDir <work-dir> -DepsPrefix <deps-prefix>
```

`tools/verify-install.ps1` builds the two dependencies from the source
directories passed with `-Av1Dir`/`-HevcDir` (or uses `-DepsPrefix`), installs
static-only and shared-only heif prefixes, generates and verifies `SHA256SUMS`,
checks tamper rejection, builds and runs the minimal consumer against both
prefixes, proves the real dynamic dependency (the shared consumer fails
without the dependency DLLs) and inspects imports with `objdump` when
available. It writes only under `-WorkDir` (default: a
`quirewise-heif-install-check` directory under the system temporary
directory). No local source-tree layout is assumed.

## Release packaging and checksums

`tools/make_release.py` builds, tests and packages a local release with the
six release classes (deterministic archives, fixed timestamps; tar.gz and
zip pairs carry identical files and bytes):

| Class | Files |
|---|---|
| source archive | `quirewise-heif-<ver>-src.tar.gz` / `.zip` (from `git archive HEAD`, clean tree required) |
| static archive | `quirewise-heif-<ver>-<platform>-static.tar.gz` / `.zip` (complete static install prefix incl. header, CMake package, docs and inner `SHA256SUMS`) |
| shared archive | `quirewise-heif-<ver>-<platform>-shared.tar.gz` / `.zip` (complete shared install prefix incl. runtime library/import library, header, CMake package, docs and inner `SHA256SUMS`) |
| public headers | `quirewise-heif-<ver>-headers.tar.gz` / `.zip` (only `include/quirewise/heif/heif.h`) |
| CMake package | `quirewise-heif-<ver>-cmake.tar.gz` / `.zip` (only `lib/cmake/QuirewiseHeif/`) |
| checksums | `SHA256SUMS` (all archives above) |

```sh
# Build: static and shared builds each run CTest; then install, archive,
# write inner + dist SHA256SUMS and self-verify.
python tools/make_release.py build --work release-work --dist dist --deps <deps-prefix>
# or build the dependencies from source:
python tools/make_release.py build --work release-work --dist dist \
    --av1-dir <av1-source> --hevc-dir <hevc-source>

# Verify: dist manifest, one-byte-tamper rejection, tar/zip pair consistency,
# inner manifests, forbidden-literal/encoding scan of every archive, source
# archive rebuild in an empty directory + CTest, consumers from the extracted
# static/shared archives (plus missing-dependency-DLL negative), import checks.
python tools/make_release.py verify --dist dist --deps <deps-prefix> --work verify-work
```

`--verify` exits non-zero on any mismatch (a tampered archive fails with the
manifest hash mismatch), and the forbidden scan rejects local/internal path
literals, local absolute paths, internal card identifiers, Python cache
entries, BOMs and CRLF line endings in tracked text.

Tests are pure C and do not invoke ffmpeg/libheif. External tools were used
only offline to create independent fixtures and reference decodes; the
fixtures are committed in `tests/data/` with a `SHA256SUMS` manifest
(`tests/data/SOURCES.md`).

CI: `.github/workflows/ci.yml` builds the two dependencies at pinned revisions,
then builds, tests, installs static/shared prefixes and runs the consumers on
Linux and Windows. The workflow references only public repositories and files
in this repository. Local execution was Windows x64 + GCC 15.2 only.

## Container layout written by 0.1.0

```text
ftyp (avif + avif/mif1/miaf  |  heic + mif1/heic)
meta
  hdlr (pict)
  pitm (item id 1)
  iloc (v0; offset/length 32-bit; one extent; absolute mdat payload offset)
  iinf (v0) -> infe (v2): item 'av01' or 'hvc1', name "image"
  iprp
    ipco: ispe (essential), pixi, colr nclx, av1C/hvcC, [clap], [irot], [imir]
    ipma (v0): descriptive properties first, then transforms in MIAF order
mdat: AV1 OBU stream (sequence header OBU + frame OBU) or length-prefixed IDR NAL
```

Decode is stricter than encode: it accepts container variants the writer does not
emit (item id widths, `idat`, `base_offset`, extra items/references, existing
properties) and rejects anything outside the supported subset with a specific
status.

## Limitations and unverified items

See `docs/CAPABILITY-MATRIX.md` §7–§8. In short:

- Only Windows x64 + GCC 15.2 was executed locally; Linux/MSVC CI is written
  but not run remotely.
- No sanitizer/fuzzing/Clang-18 cleanliness run; local GCC warning-as-error and
  static checks were used instead (Clang-18 cleanliness is unverified).
- The HEVC decoder inherits quirewise-hevc's deblocking rounding difference (≤2 on
  x265-default CTB32/64 streams); HEIC fixtures and deblocking-disabled
  streams are exact.
- Lossy quality floors are registered only for the test patterns listed in
  `docs/CAPABILITY-MATRIX.md` §6; they are not general rate-distortion
  guarantees.
- 10/12-bit, animation, alpha compositing, grid/overlay composition, fractional
  clean aperture and HEVC lossless are not implemented (extension list).

## License

Apache-2.0 — see [LICENSE](LICENSE). Fixture provenance and third-party notices:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and
[tests/data/SOURCES.md](tests/data/SOURCES.md).
