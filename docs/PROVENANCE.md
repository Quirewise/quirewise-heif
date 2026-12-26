# Provenance, migration mapping and old-tree retirement

## 1. Sources inspected

| Source | Revision | Role |
|---|---|---|
| `quirewise-image` | `2a3c34121142dd0a7f355fdda22af525e07bc408` | Read-only reference for the first-party HEIF container code, HEIF property names, error behaviour, and the AVIF/HEIC fixtures. Not modified. |
| `quirewise-av1` (QuirewiseAv1) | `7dd7eb14dbce2a5435adc53aaf8e4193e9b67f74` | Public AV1 API (`<quirewise/av1/av1.h>`) used for `av01` decode/encode. Earlier build: `2e54e62d85c0eee8752a928839599d59033f49b7` (same public header). |
| `quirewise-hevc` (quirewise-hevc) | `a944ee126a9b3731a747c650b748d4020ea22aba` | Public HEVC API (`<quirewise/hevc/hevc.h>`) used for `hvc1`/`hev1` decode/encode. Earlier verified revisions: `934d1b17…`, `b217453e…` (same public header; superseded). |
| Archived conformance corpus mapping | `2b75153a99e6b51fda87bb49410d26559f1c2e61` | Mapping of the two HEIF corpus entries (`avif-plain-01`, `heic-intra-01`) to `tests/data/ci/image/`. |

All rights: Quirewise first-party code is Apache-2.0; the two corpus entries are
CC0-1.0. Details in `THIRD_PARTY_NOTICES.md` and `tests/data/SOURCES.md`.

## 2. Old → new mapping (Image → quirewise-heif)

The implementation in this repository was written new for the HEIF library.
The old Image files below were read as behavioural reference; their
responsibilities map as follows.

| Old file (`quirewise-image/src/v03/image/src/formats/image/`) | Old function / responsibility | New file / function in `quirewise-heif` |
|---|---|---|
| `heif_parser.c` | `qwimage_avif_probe`, `bmff_read_box`, `bmff_parse_meta` (probe of ftyp/meta/mdat) | `src/heif_util.c` `heif_box_read`; `src/heif_api.c` `qwheif_probe`, `probe_meta`; `src/heif_parse.c` `heif_parse_container`, `parse_ftyp`, `parse_meta` |
| `heif_item.c/h` | `qwimage_heif_extract`, `heif_parse_infe/iinf/pitm/iloc/ipco/ipma/iprp/iref/meta`, `heif_resolve_payload`, `heif_item_property`, `heif_read_ispe`, `qwimage_heif_fourcc` | `src/heif_parse.c` (`parse_infe`, `parse_iinf`, `parse_pitm`, `parse_iloc`, `parse_ipco`, `parse_ipma`, `parse_iprp`, `parse_iref`, `validate_locations`, `validate_references`, `heif_item_payload_copy`); `src/heif_props.c` (`apply_ispe`, `apply_pixi`, `apply_colr`, `apply_av1c`, `apply_hvcc`, `apply_irot`, `apply_imir`, `apply_clap`, `apply_auxc`, `apply_pasp`, `heif_apply_properties`); `src/heif_util.c` `heif_fourcc` |
| `image_avif.c` | `qwimage_avif_probe`, `qwimage_avif_decode_page`, `qwimage_avif_decode_yuv8`, `avif_convert_identity`, `avif_convert_yuv` | `src/heif_codec_av1.c` `heif_av1_decode_item`; RGB/YUV conversion by QuirewiseAv1 `qwav1_decode_rgb8` / `qwav1_decode` (QuirewiseAv1's `av1_color.c` is the migration of `avif_convert_*`); transforms in `src/heif_transform.c`; output selection in `src/heif_api.c` |
| `image_heic.c` | `qwimage_heic_probe`, `qwimage_heic_decode_page`, `heic_headers`, `heic_decode_slice`, `heic_sao_apply`, `heic_picture_to_rgb` | `src/heif_codec_hevc.c` `heif_hevc_decode_item`, `hevc_build_annexb`, `hevc_split_annexb`, `heif_hevc_parse_config`; HEVC slice/SAO/RGB work by quirewise-hevc `qwhevc_decode` / `qwhevc_decode_rgb24` (quirewise-hevc's `hevc_*` and `hevc_api.c` absorb `heic_decode_slice`, `heic_sao_apply` and `heic_picture_to_rgb`) |
| — (new) | Container writer, `av1C`/`hvcC` construction, transform application, encode entry points, multi-item/reference API | `src/heif_write.c`, `src/heif_codec_av1.c` (`heif_av1_encode_rgb`, `av1_build_config`), `src/heif_codec_hevc.c` (`heif_hevc_encode_rgb`, `hevc_build_hvcc`, `hevc_ptl_from_sps`), `src/heif_transform.c`, `src/heif_api.c` |

### Key old-symbol → new-symbol summary

| Old symbol | New symbol |
|---|---|
| `qwimage_avif_probe` | `qwheif_probe` (+ `qwheif_parse` / `qwheif_decode_avif`) |
| `qwimage_heic_probe` | `qwheif_probe` + `qwheif_decode_heic` |
| `qwimage_heif_extract(data, size, fourcc, &info)` | `qwheif_parse` → `QwHeifFile` item table; `qwheif_decode_item` / `qwheif_decode` |
| `qwimage_avif_decode_page` | `qwheif_decode` / `qwheif_decode_avif` (RGB24) |
| `qwimage_avif_decode_yuv8` | `qwheif_decode` with `QWHEIF_OUTPUT_YUV8` |
| `qwimage_heic_decode_page` | `qwheif_decode_heic` (RGB24) |
| `heic_headers` | `heif_hevc_parse_config` + `hevc_build_annexb` in `heif_codec_hevc.c` |
| `qwimage_heif_fourcc` | `QWHEIF_FOURCC` macro / `heif_fourcc` |
| `QwHeifImageInfo` (payload + alpha payload + ispe/pixi/colr/config) | `QwHeifFile` + `QwHeifItem` (extents, ispe, pixi, nclx/ICC, config, transforms, refs) |

## 3. Behaviour differences and deliberate extensions

1. **New capabilities** beyond the old extractor: container writing (AVIF and
   HEIC), multi-item parsing and decode-by-item-id, `thmb`/`auxl`/`cdsc`/`dimg`
   references, `irot`/`imir`/`clap` application, `idat` construction, `iloc`
   v1/v2 with `base_offset`, `infe` v3, `iinf` v1, `iref` v1, `ipma` v1 with
   15-bit property indices, multiple extents joined for decode,
   `pasp`/`auxC`/ICC parsing, `colr` nclx exposure.
2. **Stricter validation**: HEIF has no per-item checksum, so box sizes, box
   extents, property payloads, codec-config consistency, reference targets and
   essential-property handling are validated and mapped to distinct status
   codes (`docs/CAPABILITY-MATRIX.md`). Out-of-range extents, missing primary
   item, unknown references, unknown essential properties and external data
   references are rejected.
3. **Alpha**: the old extractor exposed an auxiliary alpha item payload but
   the old page decoders did not composite it. This library parses
   `auxl`/`auxC` and keeps auxiliary items decodable by id, but still does not
   composite alpha; that remains an extension item.
4. **HEVC RGB conversion** remains the fixed limited-range BT.601 path now
   owned by quirewise-hevc (`qwhevc_decode_rgb24`); this library rejects HEIC
   containers whose `colr` declares a non-BT.601 matrix or full range when RGB
   output is requested (YUV output reports the declared metadata).
5. **pixi tolerance**: some independent AVIF samples declare
   `pixi num_channels = 1` (8 bits) for a 4:2:0 image; this library checks only
   the bit depths (must be 8) and does not require three channels.
6. **Old Image fixture compatibility**: all 12 AVIF and 2 HEIC fixtures decode
   to the same RGB24 bytes as the Image reference files (and to the native
   YUV planes produced by ffmpeg), verified byte-for-byte.

## 4. Old-tree retirement notes

Independent capability plus equivalent evidence must exist before any old
implementation is removed. At this release:

**Ready for Image integration to consume** (subject to that integration,
regression and independent verification):

- Image AVIF/HEIC **container** code: `heif_parser.c`, `heif_item.c`,
  `heif_item.h` can be retired once Image calls `quirewise-heif` and the
  regression fixtures listed in `tests/data/SOURCES.md` pass.
- Image AVIF/HEIC **decode front ends**: `image_avif.c` and `image_heic.c`
  can be retired once Image replaces them with `qwheif_decode_avif` /
  `qwheif_decode_heic` and keeps equivalent regression evidence.
- Image AVIF/HEIC **encode placeholders** (`qwimage_avif_encode_page`,
  `qwimage_heic_encode_page`, both returning `-5`): this library now delivers
  real encode paths; Image may replace the placeholders and advertise AVIF/HEIC
  encoding according to the subset documented here.
- Image `tests/data/formats/avif_*`, `heic_*` fixtures: keep as Image
  regression references (or transfer ownership after adoption); this
  repository has byte-identical copies in `tests/data/known/`.

**Do not remove / coordinate**:

- `codec_bits.*` is shared by the Image AV1, HEVC and JXL families; per the
  QuirewiseAv1 and quirewise-hevc handoffs it must stay until the HEVC and JXL
  integrations are complete (Image maintenance decides).
- Image's AV1 decoder files are already migrated to `quirewise-av1`; HEVC
  files to `quirewise-hevc`. Their retirement follows the AV1 dependency, HEVC
  dependency and Image integration evidence; this library does not own those
  files.
- Any code that still references `heif_item.h` or the old symbols must be
  migrated before deletion (use the mapping table above).

**Equivalence evidence available from this release**:

- 12 AVIF + 2 HEIC independent samples: RGB24 byte-identical to the Image
  reference and YUV byte-identical to ffmpeg native-format reference;
- corpus entries decoded from their mapped paths;
- synthetic multi-item/thumbnail/auxiliary/Exif, derived-item rejection,
  orientation/clap, `idat`, multi-extent and variant-syntax coverage;
- encode round trips (AVIF lossless bit-exact; AVIF lossy and HEIC with
  registered PSNR/max-error bounds) and offline ffmpeg decode of
  quirewise-heif-produced containers;
- 58 negative cases with stable status codes.

This repository has not modified Image, QuirewiseAv1 or quirewise-hevc.
Removal is the Image integration's call after that integration and the
independent verification required by the project plan.
