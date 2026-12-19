# Capability matrix and extension list

Version 0.1.0 (ABI 1) · 2026-12-16 (UTC) · first-party Quirewise implementation.

Status vocabulary (five implementation states; `N/A` marks an axis that does
not apply and is not a sixth capability state):

| Status | Meaning |
|---|---|
| 已实现并实测 | Implemented and exercised by an automated test in this repository with a recorded result (all CTest groups exit 0). |
| 已实现未实测 | Code path exists but no test in this repository exercises it. |
| 仅探测 | Recognised/validated at container level only; the feature itself is not supported. |
| 不支持 | Explicitly rejected or absent; a negative case or documented boundary covers the restriction. |
| 占位 | Constant-failure placeholder. **None in this repository.** |

Evidence commands (run from the repository root; all groups exit 0 unless
noted; kept with the release verification logs):

```text
cmake -S . -B <build> -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<deps> \
      -DBUILD_TESTING=ON -DQUIREWISE_HEIF_WARNINGS_AS_ERRORS=ON
cmake --build <build>
ctest --test-dir <build> --output-on-failure          # 6/6 groups
<build>/bin/quirewise_heif_tests <api|container|known|roundtrip|orientation|negative> tests/data
python tools/sha256sums.py verify tests/data
powershell -NoProfile -ExecutionPolicy Bypass -File tools/verify-install.ps1
```

Fixtures are identified by their SHA-256 in `tests/data/SHA256SUMS`; the main
independent samples are:

| Fixture | SHA-256 | Origin |
|---|---|---|
| `avif_plain_32x24.avif` | `39f81adf…59460` | libaom still image (Image / corpus `avif-plain-01`) |
| `avif_420_matrix6_32x24.avif` | `a2cce10c…2463d` | libaom 4:2:0, BT.601 full |
| `avif_aom444_64x48.avif` | `8a533bd7…c7432` | libaom 4:4:4, limited |
| `avif_cdef_fi_32x24.avif` | `2b55a749…593dc` | libaom, CDEF/filter-intra |
| `avif_lossless_32x24.avif` | `6075d999…56cc` | libaom lossless |
| `avif_lr_64x64.avif` | `70aa0052…36f1` | libaom loop restoration |
| `avif_ramp_256x256.avif` | `62b235e5…f7f5` | libaom identity 4:4:4 |
| `avif_rav1e420_64x48.avif` | `8a263eb2…52fc6` | rav1e 4:2:0 |
| `avif_rav1e_128x96.avif` | `378e7b42…f6d0` | rav1e 4:4:4 |
| `avif_sgr_96x96.avif` | `96206afb…35a8` | libaom SGR/restoration |
| `avif_svt_128x96.avif` | `108368ad…ffd84` | SVT-AV1 4:2:0 |
| `avif_svt_64x64.avif` | `fecffb32…c3b3b` | SVT-AV1 4:2:0 |
| `heic_intra_32x24.heic` | `fc0cf6f1…f3837` | libheif/x265 (Image / corpus `heic-intra-01`) |
| `heic_rows_128x96.heic` | `5c165f47…33c6` | libheif/x265, WPP rows |
| `negative/tenbit.avif` | `a183748c…6b69` | ffmpeg 7.1.1/libaom 10-bit |
| `negative/hevc_10bit.heic` | `b47b0403…697b` | x265 10-bit repacked |
| `negative/hevc_444.heic` | `e2aa9652…61f3` | x265 4:4:4 repacked |
| `negative/hevc_pslice.heic` | `70a9f40c…8121` | x265 P-slice repacked |
| `negative/hevc_two_pictures.heic` | `89773dc5…e223` | x265 two pictures repacked |

Full hashes: `tests/data/SHA256SUMS`.

## 1. Container (ISO/IEC 14496-12 / ISO/IEC 23008-12)

| Capability | Status | Evidence / notes |
|---|---|---|
| Probe HEIF family (AVIF/HEIC/HEIF/MIAF brands, `meta` + `hdlr pict` + `pitm`/`iloc`/`iinf`/`iprp` + `mdat`/`idat`) | 已实现并实测 | `test_api: test_probe`, `test_negative` probe column (all 58 cases) |
| Reject non-HEIF / truncated / malformed top-level structure | 已实现并实测 | `test_negative`: empty, tiny, garbage, truncated ftyp/meta/mdat, trailing bytes, bad box size, bad brand, missing meta/mdat → `TRUNCATED`/`MALFORMED`/`INVALID_ARGUMENT` |
| Parse `ftyp` (major + compatible brands, minor version) | 已实现并实测 | `test_container: test_known_structure`; unknown brands → `MALFORMED` |
| Parse `meta`/`hdlr` (`pict`), `pitm` (v0/v1) | 已实现并实测 | `test_container`; negatives: bad handler, two pitm, missing pitm (`NO_PRIMARY`) |
| Parse `iinf` (v0/v1) / `infe` (v2/v3): item id, type, name, hidden flag, protection index | 已实现并实测 | known fixtures (v2), `variant_v1v3.avif` (v3 + iinf v1 + item names); protected item → `UNSUPPORTED_ITEM`; duplicate/empty `iinf` → `MALFORMED` |
| Parse `iloc` v0/v1/v2: 4/8-byte offsets, `base_offset`, multiple extents, construction method 0 (file) and 1 (`idat`) | 已实现并实测 | known fixtures; `idat_avif.avif` (method 1); `variant_v1v3.avif` (v2, base_offset); `multi_extent_avif.avif` (2 extents joined); method 2 → `UNSUPPORTED_ITEM`; external data reference → `INVALID_REFERENCE`; out-of-range extent → `MALFORMED` |
| Parse `iref` v0/v1: `thmb`, `auxl`, `cdsc`, `dimg` references | 已实现并实测 | `multi_avif.avif`/`multi_heic.heic` (`thmb`/`auxl`/`cdsc`), `grid_primary.avif`/`iovl_primary.avif` (`dimg`), `variant_v1v3.avif` (v1); missing source/target → `INVALID_REFERENCE` |
| Parse `iprp`/`ipco`/`ipma` (v0/v1, 7/15-bit indices, essential bit) | 已实现并实测 | known fixtures (`av1C` essential), `variant_v1v3.avif` (v1, flags 1, 15-bit); unknown property index/item → `INVALID_REFERENCE`; reserved flags → `MALFORMED` |
| Parse `idat` payload container | 已实现并实测 | `idat_avif.avif` (no `mdat`; payload equals known OBU stream) |
| Multiple extents joined in order | 已实现并实测 | `multi_extent_avif.avif`: payload copy equals known OBU stream; RGB decode equals reference |
| Write AVIF container (`ftyp avif`, `meta`, `pitm`, `iloc`, `iinf`, `iprp`, `mdat`, `av01` item, `av1C`, `colr`, `pixi`, `ispe`) | 已实现并实测 | `test_roundtrip` lossless/lossy; parsed back and decoded; ffmpeg offline decode |
| Write HEIC container (`ftyp heic`, `hvc1` item, `hvcC`, `colr` BT.601 limited, `pixi`, `ispe`) | 已实现并实测 | `test_roundtrip`; parsed back and decoded; ffmpeg offline decode |
| Item type dispatch: `av01`, `hvc1`, `hev1`; derived/other items rejected | 已实现并实测 | `test_container` (grid/iovl/Exif → `UNSUPPORTED_ITEM`), `test_negative`; `avif`/`heic` explicit entry points reject the other codec (`UNSUPPORTED_ITEM`, `test_known`) |
| Item payload ownership / copy API | 已实现并实测 | `qwheif_item_copy_payload` in `test_container` (known, idat, multi-extent, unknown id) |
| Protected items, item construction method 2 | 不支持 | rejected `UNSUPPORTED_ITEM` (`protected_item.avif`, `iloc_method2.avif`) |
| External data references (`data_reference_index != 0`) | 不支持 | rejected `INVALID_REFERENCE` (`iloc_ext_ref.avif`) |
| Item references other than `thmb`/`auxl`/`cdsc`/`dimg` | 已实现未实测 | generic parser validates source/target existence for any reference type; only the four named types are exercised |
| `iloc` multi-extent with non-contiguous ranges | 已实现未实测 | `heif_item_payload_copy` joins arbitrary extents; only contiguous split is tested |
| Item groups / entity groups (`grpl`), collections | 不支持 | ignored (`grpl` boxes are skipped); out of scope for still single images → extension list |
| Unrecognised properties: ignored when non-essential, rejected when essential | 已实现并实测 | `unknown_nonessential.avif` decodes; `unknown_essential.avif` → `UNSUPPORTED_ITEM` |
| Descriptive properties after the first transformative/unrecognised property ignored per §6.5.1 ordering | 不支持 | quirewise-heif parses all associated properties regardless of position; only MIAF-ordered files are written → extension list |
| File-path I/O, streaming, zero-copy item views | 不支持 | Memory buffer API only (`qwheif_parse` borrows the caller's buffer); extension list |

## 2. Item properties and transforms

| Capability | Status | Evidence / notes |
|---|---|---|
| `ispe` (coded width/height) | 已实现并实测 | all fixtures; zero dimension → `INVALID_PROPERTY`; mismatch with bitstream → `INVALID_PROPERTY` |
| `pixi` (channel count, bit depths; 1-channel and 3-channel fixtures tolerated) | 已实现并实测 | `avif_420_matrix6_32x24.avif` (1 channel, 8 bits), roundtrip (3×8); bit depth 10 → `UNSUPPORTED_BIT_DEPTH`; malformed count/size → `INVALID_PROPERTY` |
| `colr` `nclx` (primaries, transfer, matrix, full range) | 已实现并实测 | parsed for known/round-trip containers; exposed on decoded image; `colr` written for both formats; HEIC non-BT.601/full-range RGB → `UNSUPPORTED_CODEC` |
| `colr` `prof`/`rICC` ICC payload exposure | 已实现未实测 | parsed and exposed via `QwHeifItem.icc_profile`; no ICC fixture/test |
| `av1C` validation and construction (marker/version, profile, level, bit depth, chroma, reserved bits, configOBUs) | 已实现并实测 | parse for 12 AVIF fixtures and encoded output; bad marker/version → `INVALID_PROPERTY`; chroma mismatch vs bitstream → `INVALID_PROPERTY` |
| `hvcC` validation and construction (configurationVersion, PTL, chroma, bit depths, lengthSize, NAL arrays) | 已实现并实测 | parse for 2 HEIC fixtures and encoded output; bad version / truncated array → `INVALID_PROPERTY`; PTL extracted from SPS of quirewise-hevc output |
| `irot` rotation 0/90/180/270 (CCW) | 已实现并实测 | 6 hand-built fixtures with independent expected RGB/YUV; encode-side round trip (4 angles); reserved bits → `INVALID_PROPERTY` |
| `imir` mirror axis 0 (vertical axis, left-right) / 1 (horizontal axis, top-bottom) | 已实现并实测 | 5 hand-built fixtures + encode-side; reserved bit → `INVALID_PROPERTY` |
| `clap` clean aperture, integral centre/offset crop | 已实现并实测 | 4 hand-built fixtures (AVIF 4:4:4, HEIC 4:2:0) + encode-side; crop taken from the coded image before rotation/mirror; out-of-bounds → `INVALID_PROPERTY`; zero denominator → `INVALID_PROPERTY`; HEIC encode accepts an odd visible aperture over an even ≥8 coded picture and RGB24 decode returns that exact size (e.g. 8×8 + 5×3 → 5×3) |
| Transform application order | 已实现并实测 | applied in `ipma` association order; writer emits MIAF order `clap` → `irot` → `imir`; combo fixtures verify order (rot+mirror+clap); `ignore_transforms` returns coded pixels |
| Fractional clean aperture, non-integral offsets, odd 4:2:0 YUV geometry | 不支持 | valid but non-integral `clap` → `UNSUPPORTED_CODEC` (`clap_nonintegral.avif`); odd 4:2:0 crop/rotation → `UNSUPPORTED_CODEC`; AVIF encode keeps the even-difference `clap` rule |
| `pasp` pixel aspect ratio exposure | 已实现未实测 | parsed into `QwHeifItem`; not applied to display aspect and not covered by a fixture |
| `auxC` auxiliary type string | 已实现并实测 | `multi_avif.avif` / `multi_heic.heic` (`urn:mpeg:mpegB:cicp:systems:auxiliary:alpha`) |
| `clli`, `mdcv`, `lsel` | 仅探测 | recognised and ignored (no semantic effect on supported still images); not tested by a fixture |
| `hwpt`/other HEIF/AVIF properties | 不支持 | unknown; ignored if non-essential, rejected if essential → extension list |

## 3. AVIF ('av01', AV1 by QuirewiseAv1)

| Capability | Status | Evidence / notes |
|---|---|---|
| Probe / parse AVIF containers | 已实现并实测 | 12 independent samples + corpus + synthetic; `test_known` (556 checks) |
| Decode 8-bit 4:2:0 (profile 0) intra key frames | 已实现并实测 | 5 independent 4:2:0 samples (libaom, rav1e, SVT-AV1): RGB24 equals Image reference, YUV equals ffmpeg native reference byte-for-byte |
| Decode 8-bit 4:4:4 (profile 1), YCbCr matrix 2/6 and identity GBR matrix 0 | 已实现并实测 | 7 independent 4:4:4 samples; RGB24 and YUV (gbrp/yuv444p) byte-exact |
| Decode matrix 1 (BT.709), full/limited range, CDEF, loop restoration | 已实现并实测 | QuirewiseAv1 decoder; quirewise-heif fixtures include limited/full, matrix 0/2/6, CDEF (`cdef_fi`) and restoration (`lr_64x64`, `sgr_96x96`) — RGB/YUV exact against ffmpeg |
| YUV8 output (identity planes G,B,R; YCbCr planes; 4:2:0/4:4:4) | 已实现并实测 | `test_known` compares planes with ffmpeg native-format files |
| Decode 10/12-bit AVIF | 不支持 | `tenbit.avif` (ffmpeg/libaom 10-bit) → `UNSUPPORTED_BIT_DEPTH`; parse reports `codec_bit_depth=10` |
| Decode profile 2 / 4:2:2 / monochrome / multi-tile / superres / inter frames | 不支持 | `av1C` validation rejects profile 2 configs (`INVALID_PROPERTY`); QuirewiseAv1 rejects these streams with `UNSUPPORTED_PROFILE`/`UNSUPPORTED_FEATURE`, mapped to `UNSUPPORTED_CODEC`; no dedicated quirewise-heif fixture (QuirewiseAv1 has negative tests) |
| Encode 8-bit lossless (`qindex=0`, 4:4:4 identity) | 已实现并实测 | 6 sizes incl. 5×3-like odd (17×13), 32×24, 64×48, 128×96; RGB24 bit-exact; YUV identity planes bit-exact; generic/wrapper identical; deterministic |
| Encode 8-bit lossy (`qindex` 1..255, 4:2:0 full-range BT.601, DC prediction + DCT) | 已实现并实测 | registered RGB bounds: gradient q80 PSNR 34.70 dB/max 43 (bound ≥30/≤64); ramp 33.13/20 (≥30/≤64); checker 34.46/13 (≥30/≤48); odd 17×13 30.11/29 (≥26/≤64); q160 64×48 31.60/46 (≥24/≤96); ffmpeg decodes produced streams |
| Encode 10/12-bit, 4:2:2, profile 2, lossy 4:4:4, non-DC prediction, CDEF/restoration | 不支持 | QuirewiseAv1 encoder subset; quirewise-heif rejects input outside its AVIF dimension limits (4096×4096, 4096×2304 pixels) with `LIMIT_EXCEEDED` |
| Animated AVIF (`avis`, tracks) | 不支持 | still-image item only; track boxes ignored → extension list |

## 4. HEIC ('hvc1'/'hev1', HEVC by quirewise-hevc)

| Capability | Status | Evidence / notes |
|---|---|---|
| Probe / parse HEIC containers | 已实现并实测 | `heic_intra_32x24.heic`, `heic_rows_128x96.heic` (corpus + Image), multi-item container |
| Decode 8-bit 4:2:0 intra, single IDR slice, X265/libheif HEIC samples | 已实现并实测 | 2 independent HEIC samples: RGB24 equals Image/ffmpeg reference, YUV420 equals ffmpeg reference byte-for-byte; quirewise-hevc reports exact match on HEIC CTB16 samples |
| Decode WPP entry points (rows) | 已实现并实测 | `heic_rows_128x96.heic` (5 entry points, CTB16) exact |
| Decode SAO / cu_qp_delta / sign data hiding / 4:4:4? | 已实现并实测 (SAO, QP delta, SDH) | HEIC samples enable SAO/deblock/cu_qp_delta/SDH; quirewise-hevc evidence |
| Decode deblocking-enabled x265 default streams | 已实现并实测 with known limitation | Inherited quirewise-hevc limitation: default x265 streams with CTB32/64 deblocking can differ from ffmpeg by ≤2 in 490/4608 bytes (PSNR 57.48 dB); HEIC CTB16 fixtures and deblocking-disabled streams are exact; old decoder had the same difference. Not fixed in quirewise-hevc/quirewise-heif. |
| Decode 10-bit HEVC | 不支持 | `hevc_10bit.heic` (x265 10-bit, hvcC depth 10) → `UNSUPPORTED_BIT_DEPTH` |
| Decode 4:4:4 HEVC | 不支持 | `hevc_444.heic` (x265 4:4:4) → `UNSUPPORTED_CODEC` |
| Decode inter P/B slices | 不支持 | `hevc_pslice.heic` → `UNSUPPORTED_CODEC`; B slices not separately tested |
| Decode multiple slices / multiple pictures | 不支持 | `hevc_two_pictures.heic` → `UNSUPPORTED_CODEC` |
| Decode tiles, PCM, transform-skip, constrained intra, dependent slices, scaling lists | 不支持 | rejected by quirewise-hevc; no dedicated quirewise-heif fixtures (quirewise-hevc negative coverage is code-level for some) |
| Decode 4:2:2 / monochrome / 12-bit | 不支持 | rejected by quirewise-hevc validation; no dedicated quirewise-heif fixture |
| Encode 8-bit 4:2:0 lossy intra (`QP` 0..51; `hvc1`; VPS/SPS/PPS in `hvcC`, IDR in `mdat`) | 已实现并实测 | registered RGB bounds: QP10 gradient 37.29 dB/max 11 (≥34/≤32); QP26 gradient 34.32/19 (≥30/≤48); ramp 35.64/19 (≥30/≤48); checker 35.42/13 (≥30/≤48); 130×66 37.26/16 (≥30/≤48); 8×8 26.83/31 (≥22/≤64); random texture 16×16 13.56/176 (≥12/≤190, stress); QP40 27.95/35 (≥24/≤64); ffmpeg decodes produced streams |
| Encode lossless HEIC | 不支持 | quirewise-hevc 0.1.0 has no lossless mode; `quality=0` means QP 0 (still lossy) and is documented/tested as not bit-exact |
| Encode raw odd dimensions | 不支持 | HEVC encoder requires even coded dimensions ≥8; odd or <8 coded RGB → `INVALID_ARGUMENT`. Image's public HEIC target pads odd/small pictures: coded even ≥8 plus `clap` restores the original visible RGB24 size |
| Encode 10/12-bit, 4:4:4, 4:2:2, monochrome, inter, tiles, WPP, SAO/deblock enabled | 不支持 | quirewise-hevc encoder subset |
| HEVC VUI / non-BT.601 RGB conversion | 不支持 | quirewise-hevc RGB output is fixed BT.601 limited; `colr` exposing another matrix or full range is rejected for RGB output; YUV output reports the declared metadata |

## 5. Cross-cutting features

| Capability | Status | Evidence / notes |
|---|---|---|
| RGB24 output | 已实现并实测 | all known/known-roundtrip/orientation tests |
| Planar 8-bit YUV output (4:2:0 and 4:4:4; identity GBR order) | 已实现并实测 | `test_known`, `test_orientation`, `test_roundtrip` |
| Primary item decode (generic, AVIF-specific, HEIC-specific entry points) | 已实现并实测 | `test_known`; wrong-engine rejection |
| Non-primary/thumbnail decode by item id | 已实现并实测 | `multi_avif.avif` (item 2 = 64×48), `multi_heic.heic` (item 2 = 128×96), grid tiles |
| Thumbnail (`thmb`) and auxiliary (`auxl`) reference lookup | 已实现并实测 | `qwheif_thumbnail_item` / `qwheif_auxiliary_item` on multi-item fixtures |
| Auxiliary alpha decoding and compositing | 不支持 | aux item payload is decodable by id when it is a supported image item, but alpha is not composited onto the primary image; no alpha output channel → extension list |
| Grid (`grid`) / overlay (`iovl`) derived images | 仅探测 | parsed and exposed with `dimg` references; decode rejected `UNSUPPORTED_ITEM` → extension list |
| Identity (`iden`) derived images | 不支持 | rejected `UNSUPPORTED_ITEM` → extension list |
| Animation / sequences (multi-frame) | 不支持 | still-image primary item only; `avis`/`msf1` tracks not interpreted → extension list |
| Multi-page | N/A | HEIF still image items; multiple items are accessible individually by id, not as pages |
| Multiple images in one file | 已实现并实测 (access by item id; primary decode) | multi-item fixtures; no gallery/pagination API |
| Encode transforms (`irot`, `imir`, `clap` written; pixels coded unchanged) | 已实现并实测 | 9 option combinations for both AVIF and HEIC in `test_orientation`; decoded output equals independently transformed base image |
| Memory/error contract (cleared outputs, repeated free, struct_size) | 已实现并实测 | `test_api`, `test_negative` |
| Thread safety | 已实现未实测 | no global mutable state by inspection; no concurrency test |
| Placeholder implementations | 无 | no constant-failure entry point; all encode/decode paths are real |

## 6. Registered distortion bounds (lossy)

Lossy quality limits are registered against the test patterns in
`tests/test_roundtrip.c`; they are a regression floor for this implementation,
not a general rate-distortion guarantee:

| Codec | Settings | RGB PSNR floor | RGB max channel error |
|---|---|---|---|
| AV1 (AVIF) | qindex 80, 32×24 gradient | ≥ 30 dB | ≤ 64 |
| AV1 (AVIF) | qindex 80, 32×24 colour ramp | ≥ 30 dB | ≤ 64 |
| AV1 (AVIF) | qindex 80, 32×24 checkerboard | ≥ 30 dB | ≤ 48 |
| AV1 (AVIF) | qindex 80, 17×13 gradient | ≥ 26 dB | ≤ 64 |
| AV1 (AVIF) | qindex 160, 64×48 gradient | ≥ 24 dB | ≤ 96 |
| HEVC (HEIC) | QP 10, 32×24 gradient | ≥ 34 dB | ≤ 32 |
| HEVC (HEIC) | QP 26, 32×24 gradient | ≥ 30 dB | ≤ 48 |
| HEVC (HEIC) | QP 26, 64×48 colour ramp | ≥ 30 dB | ≤ 48 |
| HEVC (HEIC) | QP 26, 72×40 checkerboard | ≥ 30 dB | ≤ 48 |
| HEVC (HEIC) | QP 26, 130×66 gradient | ≥ 30 dB | ≤ 48 |
| HEVC (HEIC) | QP 26, 8×8 gradient | ≥ 22 dB | ≤ 64 |
| HEVC (HEIC) | QP 26, 16×16 deterministic random texture | ≥ 12 dB | ≤ 190 |
| HEVC (HEIC) | QP 40, 32×24 gradient | ≥ 24 dB | ≤ 64 |

AVIF lossless is bit-exact and therefore needs no distortion bound.

## 7. Extension list (后续扩展清单)

Not supported in 0.1.0; retained for the Image integration/downstream verification and release packaging release planning. No
item is dropped when the round ends. Priorities: P0 = required for the next
Image integration milestone; P1 = next capability tranche; P2 = later.

| # | Standard area | Feature | Current state | Prerequisite / priority |
|---|---|---|---|---|
| E1 | HEIF item properties / auxiliary images | Alpha auxiliary image (`auxl` + `auxC` + `alpha` auxiliary type) decode and compositing onto the primary image; alpha channel output | aux item metadata/refs parsed; not composited | Requires monochrome/alpha coding support in QuirewiseAv1 (AV1) / quirewise-hevc (HEVC) or an 8-bit auxiliary codec path → P1 |
| E2 | HEIF derived images (`grid`) | Image grid composition (`grid` item payload: rows/columns/output sizes + `dimg` refs) | parsed and rejected at decode | Pure container composition; can be implemented in quirewise-heif without codec changes → P1 |
| E3 | HEIF derived images (`iovl`) | Overlay composition (canvas fill/offset + `dimg` refs) | parsed and rejected at decode | Pure container composition → P1 |
| E4 | HEIF derived images (`iden`, `tili`) | Identity and tile derived images | rejected `UNSUPPORTED_ITEM` | Low effort once grid infrastructure exists → P2 |
| E5 | HEIF item properties §6.5 / AVIF | Fractional clean aperture: rational `clap` sizes/offsets and chroma-aware cropping for 4:2:0; odd-dimension 4:2:0 rotation | non-integral data or odd 4:2:0 → `UNSUPPORTED_CODEC`; odd HEIC apertures over even coded pictures are supported for RGB24 | Clean-aperture math + chroma phase handling → P1 |
| E6 | HEIF sequence / AVIF animation (`avis`, `hevs`) | Track boxes (`moov`/`trak`/`stbl`), sample tables, frame timing, edit lists, sequence brands | not interpreted; still primary item only | Requires a sequence/track layer (may be driven by the Image sequence work) → P1 |
| E7 | ISO/IEC 14496-12 / HEIF §6.5.1 | Property association ordering semantics: descriptive properties after the first transformative/unrecognised property must be ignored | all associated properties are parsed | Parser refinement + new negative/positive fixtures → P1 |
| E8 | ISO/IEC 23008-12 item groups / collections | Item groups (`grpl`), entity groups, multiple primary items/galleries | `grpl` skipped; single primary item | Container feature; likely part of the Image sequence work → P2 |
| E9 | AVIF / HEIF metadata | Exif, XMP, MPEG-7, `mime` item exposure (currently `item_copy_payload` only for Exif/mime payloads, no typed metadata API) | items parsed; Exif decode rejected `UNSUPPORTED_ITEM` | Thin accessor API; low risk → P1 |
| E10 | AVIF auxiliary/gain/layered items | `tmap` gain maps, `a1lx` layered image indexing, `lsel` layer selection | `a1lx` unknown (rejected if essential); `lsel` ignored | After E1/E2; depends on codec bit-depth/layer support → P2 |
| E11 | Colour | ICC profile application (CMS), display metadata (`clli`, `mdcv`, `pasp` application), HEVC VUI colour interpretation, non-BT.601 HEVC RGB conversion | ICC/pasp/clli/mdcv parsed or ignored; HEVC RGB fixed BT.601 limited | quirewise-hevc VUI/RGB work + optional colour conversion (no third-party CMS allowed) → P1 (HEVC), P2 (ICC) |
| E12 | AV1 codec subset (via QuirewiseAv1) | 10/12-bit, 4:2:2, profile 2, monochrome, multi-tile, super-resolution, inter frames; encoder CDEF/CFL/filter-intra/intrabc and non-DC prediction; non-8-aligned CDEF/CFL edge accuracy | rejected by QuirewiseAv1 and mapped by quirewise-heif to `UNSUPPORTED_BIT_DEPTH` / `UNSUPPORTED_CODEC`; 10-bit covered by a quirewise-heif negative fixture | QuirewiseAv1 roadmap; quirewise-heif must add container/property support (10-bit `pixi`, `av1C` fields) and fixtures → P1 |
| E13 | HEVC codec subset (via quirewise-hevc) | 10/12-bit, 4:2:2, 4:4:4, monochrome, tiles, multiple slices/pictures, PCM, transform-skip, constrained intra, dependent slices, scaling lists; deblocking rounding alignment with reference decoders; WPP for CTB32/64 | rejected by quirewise-hevc (10-bit/4:4:4/P-slice/multi-picture covered by quirewise-heif negatives) | quirewise-hevc roadmap; quirewise-heif adds bit-depth/property tests → P1 |
| E14 | HEVC container properties | `hvcC` with in-band parameter sets for `hev1` (no hvcC VPS/SPS/PPS), multiple parameter-set arrays, `lhvC` layered HEVC | `hvcC` required; in-band parameter sets not supported without hvcC arrays | Parser/codec assembly extension → P2 |
| E15 | Test/verification infrastructure | True Clang-18 cleanliness scan, ASan/UBSan/Valgrind runs, fuzzing of container parser, Linux/MSVC CI execution, 10-bit HEVC/AVIF generation fixtures, B-slice HEVC fixture, ICC/pasp fixtures, non-contiguous multi-extent fixture, 4:2:2/monochrome negatives at quirewise-heif level | local GCC static checks only; CI written but not run remotely; sanitizers not run | follow-up work with the governance check tool → P0 for governance closure, P1 for robustness |
| E16 | API ergonomics | File-path I/O helpers, streaming/bounded-memory item payload access (zero-copy view), configurable item/property limits, multi-image enumeration helpers | buffer API only; limits compile-time constants | P2 |
| E17 | Animated HEIC / multi-image galleries and display order | as E6/E8 for HEIC; gallery/primary selection | not supported | P2 |
| E18 | Container parsing breadth | 64-bit box sizes for writer, `uuid` processing, `free`/`skip` passthrough, unknown box preservation on rewrite, `meta` version 1 fields | reader accepts 64-bit/`uuid`/unknown boxes; writer emits minimal layout; metadata not preserved on rewrite | P2 |

## 8. Evidence limitations and unverified items

- Only Windows x64 with GCC 15.2 (MinGW-w64) + CMake 3.29.2 was executed
  locally. The Linux and Windows MSVC CI workflow is committed but was not run
  remotely.
- No sanitizer (ASan/UBSan/Valgrind) or fuzzing run; memory safety is covered
  by API/negative/round-trip tests and code review only.
- No true Clang-18 cleanliness run (Clang 18 is not installed locally); a
  local GCC warning-as-error + static scan equivalent was used and its
  limitations are recorded with the release verification logs.
- 10-bit AVIF decode is rejected before the codec (pixi/av1C); 12-bit streams
  are not separately constructed at quirewise-heif level.
- Only 8-bit YUV output was tested; no RGB conversion matrix 1 (BT.709) sample
  is among the committed fixtures (QuirewiseAv1's own tests cover matrix 1/9/10 and
  non-8-aligned edge behaviour).
- The deblocking rounding difference in quirewise-hevc applies to x265-default CTB32/64
  streams; no such stream is part of the quirewise-heif corpus (HEIC fixtures use CTB16).
