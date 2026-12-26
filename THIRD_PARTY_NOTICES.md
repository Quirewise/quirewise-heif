# Third-party notices and provenance

`quirewise-heif` is first-party Quirewise code released under the Apache-2.0 licence
(see `LICENSE`). It contains **no third-party source code, libraries, ported
implementations, generated tables or fonts**:

- container parsing, writing and property handling are implemented in this
  repository from the public ISO/IEC 14496-12, ISO/IEC 23008-12 and AVIF
  specifications;
- AV1 coding is delegated to the first-party `quirewise-av1` library through
  its public API;
- HEVC coding is delegated to the first-party `quirewise-hevc` library through
  its public API.

No third-party codec library is linked, loaded or executed at build time,
runtime or during the automated test suite.

## Test fixtures

The committed fixtures under `tests/data/` are data only.

| Set | Origin | Licence / redistribution |
|---|---|---|
| `known/*.avif` | Copied from `quirewise-image` (`2a3c34121142dd0a7f355fdda22af525e07bc408`), `tests/data/formats/`; encoded originally with libaom, rav1e and SVT-AV1 from synthetic patterns (see the shared fixture baseline). | First-party fixture set; synthetic content; redistributable (corpus maps AVIF/HEIC corpus entries as CC0-1.0). |
| `known/*.heic` | Copied from `quirewise-image`; produced by libheif `heif-enc` with the x265 backend from synthetic patterns. | Same as above. |
| `known/*.rgb24` | Reference pixels recorded by `quirewise-image`; independently reproduced by ffmpeg 7.1.1 decoding of the same files during quirewise-heif (byte-identical). | Reference data, synthetic content. |
| `known/*.yuv` | Native-format decode (yuv420p / yuv444p / gbrp) produced offline with ffmpeg 7.1.1 from the same independent samples. | Reference data, synthetic content. |
| `ci/image/*` | The two corpus entries `avif-plain-01` and `heic-intra-01` (byte-identical to the Image fixtures). | CC0-1.0 per corpus manifest; redistributable. |
| `negative/tenbit.avif` | 10-bit AV1 still image generated offline with ffmpeg 7.1.1 (`libaom-av1`, `-still-picture 1`, `yuv420p10le`) from a synthetic test pattern. | Synthetic content; redistributable. |
| `negative/hevc_*.heic` | Repacked by `tools/make_fixtures.py` from independent x265 streams (`unsupported_10bit.hevc`, `unsupported_444.hevc`, `unsupported_p_slice.hevc`, `unsupported_two_pictures.hevc`) committed in `quirewise-hevc` (`1f5fea99…`, generated with ffmpeg 7.1.1/libx265). | Synthetic content; redistributable. |
| `synthetic/*`, `negative/*` (other) | Hand-built or mutated by `tools/make_fixtures.py` from the fixtures above; expected pixels are computed independently in Python. | First-party generated data. |

The external programs mentioned above (ffmpeg 7.1.1, libaom, rav1e, SVT-AV1,
x265, libheif) were used only offline to create independent samples or
reference decodes for comparison. They are **not** build, runtime or test
dependencies of this repository, and no code or tables from them are included.

## Reference material

The pre-existing first-party HEIF container code in `quirewise-image`
(`heif_parser.c`, `heif_item.c/h`, `image_avif.c`, `image_heic.c`, Apache-2.0,
revision `2a3c34121142dd0a7f355fdda22af525e07bc408`) was inspected read-only as
reference for behaviour and provenance. The new implementation in this
repository was written for quirewise-heif; the old-to-new mapping is documented in
`docs/PROVENANCE.md`.

## References used for standard behaviour

- ISO/IEC 14496-12 — ISO base media file format (boxes, `meta`, `iloc`, `iinf`,
  `iref`, `iprp`/`ipco`/`ipma`, `clap`).
- ISO/IEC 23008-12 — HEIF image file format (image items, item properties,
  `irot`, `imir`, `ispe`, `pixi`, `colr`, `auxC`, `auxl`, `thmb`).
- AV1 Image File Format (AVIF) specification — `av1C`, `av01` items,
  MIAF profile (`clap` → `irot` → `imir` ordering, essential properties).
- ITU-T H.265 / ISO/IEC 23008-2 and AV1 bitstream specifications only through
  the public `quirewise-hevc` / `quirewise-av1` APIs.
