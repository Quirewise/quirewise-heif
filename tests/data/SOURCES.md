# Fixture sources, licences and hashes

All fixtures are binary data committed under `tests/data/`. The complete
SHA-256 manifest is `tests/data/SHA256SUMS` (verify with
`python tools/sha256sums.py verify tests/data`). Tests read these files at
runtime; they are not linked into the library.

## 1. Known independent samples (`known/`)

Copied read-only from `quirewise-image`
(`2a3c34121142dd0a7f355fdda22af525e07bc408`), `tests/data/formats/`. The two
corpus entries (`avif_plain_32x24.avif`, `heic_intra_32x24.heic`) are also
present at their mapped target paths under `ci/image/` with identical bytes.

| File | SHA-256 | Encoder / origin | Reference `.rgb24` | Reference `.yuv` (native format) |
|---|---|---|---|---|
| `avif_plain_32x24.avif` | `39f81adfd88e46d8e40bec65d2068616ff0b0a32fb462d03723402c218469460` | libaom still image (corpus `avif-plain-01`, CC0-1.0) | Image reference; equal to ffmpeg 7.1.1 decode | gbrp (identity 4:4:4) |
| `avif_420_matrix6_32x24.avif` | `a2cce10ce441ca294f06a12311497a1b7587a83c020dd718a4b657af0562463d` | libaom, 4:2:0, BT.601 full range | Image reference; equal to ffmpeg | yuv420p |
| `avif_aom444_64x48.avif` | `8a533bd7f4e72168180efa2c81e5077cc5853c6e96fd8f5727a4da1cc00c7432` | libaom, 4:4:4, limited | Image reference; equal to ffmpeg | yuv444p |
| `avif_cdef_fi_32x24.avif` | `2b55a7499b201937a1f66e37232dc708bbe855a4bf71e8ee285fb6fc265593dc` | libaom, CDEF/filter-intra | Image reference; equal to ffmpeg | gbrp |
| `avif_lossless_32x24.avif` | `6075d9993eaabf9b9e77de6536c35cff47d7a9a151e723dbe7850c077fac56cc` | libaom, lossless | Image reference; equal to ffmpeg | gbrp |
| `avif_lr_64x64.avif` | `70aa0052db78be5207912a67b2c1f7044eb5ea6e48cd3ae0869cc12096c936f1` | libaom, loop restoration | Image reference; equal to ffmpeg | gbrp |
| `avif_ramp_256x256.avif` | `62b235e56798052f32056e60c7dd6eb7bf0732a646b8128654e80d50cba4f7f5` | libaom, 256×256 | Image reference; equal to ffmpeg | gbrp |
| `avif_rav1e420_64x48.avif` | `8a263eb287d2118db03ad78daaedcb35e481f049c79bf625b9479326a5d52fc6` | rav1e, 4:2:0, limited | Image reference; equal to ffmpeg | yuv420p |
| `avif_rav1e_128x96.avif` | `378e7b420aa6bd6779ab75eb4fb2c66ffeca369a6226986a4980646efbd6f6d0` | rav1e, 4:4:4, limited | Image reference; equal to ffmpeg | yuv444p |
| `avif_sgr_96x96.avif` | `96206afbc291933942661c7181e1bd27786065f9942dc32b2550736c8fd435a8` | libaom, SGR/restoration | Image reference; equal to ffmpeg | gbrp |
| `avif_svt_128x96.avif` | `108368adf39311c741332f64cc37c6af299d25c81bf6c6c9b563a7a24e9ffd84` | SVT-AV1, 4:2:0 | Image reference; equal to ffmpeg | yuv420p |
| `avif_svt_64x64.avif` | `fecffb3272e9c2b4209aa5b868f18828e6c3009cd015aa74af563f593fec3b3b` | SVT-AV1, 4:2:0 | Image reference; equal to ffmpeg | yuv420p |
| `heic_intra_32x24.heic` | `fc0cf6f155a8e74ac3ea044d788d43a27203a082aac743ceb550d3630abf3837` | libheif `heif-enc` (x265) (corpus `heic-intra-01`, CC0-1.0) | Image reference; equal to ffmpeg | yuv420p |
| `heic_rows_128x96.heic` | `5c165f47e24dbb39ee4d793243dc8e06a2999804f596b5fe689afe190a4e33c6` | libheif `heif-enc` (x265), WPP rows | Image reference; equal to ffmpeg | yuv420p |

Notes:

- `.rgb24` files are the Image reference pixels (`<file>.rgb24`); during quirewise-heif
  every one was independently re-decoded with ffmpeg 7.1.1 and found
  byte-identical.
- `.yuv` files (`<stem>.yuv`) are native-format planes produced offline with
  ffmpeg 7.1.1 (`-f rawvideo -pix_fmt <native>`): `yuv420p` = Y + Cb + Cr,
  `yuv444p` = Y + U + V, `gbrp` = G + B + R. quirewise-heif's YUV output must match them
  byte-for-byte (it does).
- The HEIC YUV references are byte-identical to the `.yuv420p` files committed
  in `quirewise-hevc` (`heic_32x24.yuv420p`, `heic_128x96_wpp.yuv420p`).
- Licence: Image is Apache-2.0; the fixtures are synthetic content (open-source
  encoders), redistributable; the two corpus entries are CC0-1.0.

## 2. corpus mapping (`ci/image/`)

| corpus entry | Target path | SHA-256 | Licence |
|---|---|---|---|
| `avif-plain-01` | `ci/image/avif_plain_32x24.avif` | `39f81adf…59460` (same as `known/avif_plain_32x24.avif`) | CC0-1.0, redistributable |
| `heic-intra-01` | `ci/image/heic_intra_32x24.heic` | `fc0cf6f1…f3837` (same as `known/heic_intra_32x24.heic`) | CC0-1.0, redistributable |

## 3. Synthetic containers (`synthetic/`)

Generated deterministically by `tools/make_fixtures.py` (helpers in
`tools/heif_fixture_lib.py`); no external codec is run by the generator.
Expected RGB/YUV pixels are computed in Python from the known reference files.

| Fixture(s) | Purpose |
|---|---|
| `multi_avif.avif`, `multi_heic.heic` | 4 items: primary, thumbnail (`thmb` → primary), auxiliary (`auxl` → primary, `auxC`), Exif (`cdsc` → primary, no payload); expected RGB for the primary, thumbnail and auxiliary items are the known references |
| `grid_primary.avif`, `iovl_primary.avif` | derived-image primary (`grid`, `iovl`) with `dimg` refs to two `av01` tiles; decode rejected, tiles decodable by id |
| `variant_v1v3.avif` | `pitm` v1, `infe` v3, `iinf` v1, `iloc` v2 with 32-bit ids and `base_offset`, `iref` v1, `ipma` v1 with flags 1 (15-bit indices, non-essential/essential) |
| `idat_avif.avif` | payload in `idat` (construction method 1), no `mdat`; payload equals the known `avif_plain` OBU stream |
| `multi_extent_avif.avif` | payload split into two contiguous extents; joined payload equals known OBU stream |
| `unknown_nonessential.avif` | extra unknown property (`abcd`) associated non-essential; decode succeeds |
| `orient_avif_*.avif`, `orient_heic_*.heic` + `.rgb24`/`.yuv`/`.meta` | 15 orientation/clean-aperture fixtures: `irot` 90/180/270, `imir` 0/1, `clap` centre/offset, combined `clap`+`irot`+`imir`; expected RGB and YUV computed independently; `ORIENTATION.tsv` lists format/base/rotation/mirror/clap |

`ORIENTATION.tsv` columns: fixture name, YUV format, base fixture, applied
rotation (degrees), mirror mode (0 none, 1 vertical axis, 2 horizontal axis),
clap applied (0/1).

## 4. Negative fixtures (`negative/`)

Generated by `tools/make_fixtures.py`; expected probe/parse/decode statuses are
encoded in `tests/test_negative.c`. Categories:

- **Raw/truncation/structure**: `empty.bin`, `tiny.bin`, `garbage.bin`,
  `trunc_ftyp.avif`, `trunc_meta.avif`, `trunc_mdat.avif`,
  `trailing_bytes.avif`, `bad_box_size.avif`, `no_ftyp.avif`,
  `bad_brand.avif`, `no_meta.avif`, `no_mdat.avif`, `bad_meta_version.avif`,
  `bad_hdlr.avif`, `no_iinf.avif`, `no_iprp.avif`, `no_iloc.avif`,
  `no_hdlr.avif`, `empty_iinf.avif`.
- **Primary/reference/association**: `missing_pitm.avif`,
  `duplicate_pitm.avif`, `primary_missing.avif`, `bad_iref_target.avif`,
  `bad_iref_from.avif`, `bad_ipma_prop.avif`, `bad_ipma_item.avif`,
  `bad_ipma_flag.avif`.
- **Item locations**: `iloc_oob.avif`, `iloc_no_extents.avif`,
  `iloc_ext_ref.avif`, `iloc_method2.avif`, `iloc_bad_size.avif`,
  `protected_item.avif`.
- **Properties**: `missing_ispe.avif`, `missing_av1c.avif`,
  `missing_hvcc.heic`, `bad_ispe_zero.avif`, `ispe_mismatch.avif`,
  `bad_av1c_marker.avif`, `bad_av1c_version.avif`,
  `av1c_chroma_mismatch.avif`, `bad_hvcc_version.heic`,
  `hvcc_trunc_array.heic`, `avif_pixi_10bit.avif`, `bad_irot.avif`,
  `bad_imir.avif`, `bad_clap_den.avif`, `clap_oob.avif`,
  `clap_nonintegral.avif`, `duplicate_ispe.avif`, `unknown_essential.avif`.
- **Codec payloads**: `avif_trunc_payload.avif`, `heic_trunc_nal.heic`.

### External independent inputs

| Input (offline) | SHA-256 | Used to build |
|---|---|---|
| `tenbit.avif` — ffmpeg 7.1.1 `libaom-av1 -still-picture 1 -pix_fmt yuv420p10le` on a 32×24 synthetic pattern | `a183748c672a4fa60bb991927210fe818bc9aab46318c163241ffa65dd046b69` | `negative/tenbit.avif` (copied) |
| `unsupported_10bit.hevc` — x265 10-bit (from `quirewise-hevc` negative fixtures) | `09eb64ecbff1cc9f4e1ebe06646238b0c20c1da6c00651c371289acd6ecb11c8` | `negative/hevc_10bit.heic` |
| `unsupported_444.hevc` — x265 4:4:4 | `4858e7dda572e80ce2af0ed3fcce4e8e7dc0a1c613dfc2a278851b992b03629e` | `negative/hevc_444.heic` |
| `unsupported_p_slice.hevc` — x265 P slice | `3c2cefea939cbbacc5f238357961a64323d47d4979665da395fd37cc0b825fe0` | `negative/hevc_pslice.heic` |
| `unsupported_two_pictures.hevc` — x265 two pictures | `6959c723119fb9efc8628e4353a6861bb9f2e25a4036628f4dd9a10d00b7aca3` | `negative/hevc_two_pictures.heic` |

The repacked HEIC files contain an `hvcC` built from the source SPS (PTL, bit
depth, chroma format, picture size) and the VCL NAL units as length-prefixed
payload; they are generated by `tools/heif_fixture_lib.py:repack_hevc_heic`.

## 5. Regenerating fixtures

```sh
# External inputs are optional; without them the five external-derived
# fixtures are skipped (they are already committed).
python tools/make_fixtures.py \
    --known tests/data/known \
    --synthetic tests/data/synthetic \
    --negative tests/data/negative \
    --external /path/to/external-inputs   # tenbit.avif + 4 x265 .hevc files
python tools/sha256sums.py generate tests/data
python tools/sha256sums.py verify tests/data
```

The generator is deterministic: re-running it reproduces identical bytes for
all synthetic and negative fixtures.
