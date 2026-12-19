/* Negative-path tests: malformed/truncated containers, missing primary item,
 * bad references, unsupported items/properties/bit depths/codec subsets and
 * output/memory contracts. */
#include "test_util.h"

#include "quirewise/heif/heif.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct NegativeCase {
    const char *file;
    int probe;                    /* expected qwheif_probe() result */
    QwHeifStatus parse_status;    /* expected qwheif_parse() result */
    QwHeifStatus decode_status;   /* expected qwheif_decode() result */
    const char *note;
} NegativeCase;

#define OK QWHEIF_OK
#define ARG QWHEIF_ERR_INVALID_ARGUMENT
#define MAL QWHEIF_ERR_MALFORMED
#define TRC QWHEIF_ERR_TRUNCATED
#define PRI QWHEIF_ERR_NO_PRIMARY
#define REF QWHEIF_ERR_INVALID_REFERENCE
#define MIS QWHEIF_ERR_MISSING_PROPERTY
#define PRP QWHEIF_ERR_INVALID_PROPERTY
#define ITM QWHEIF_ERR_UNSUPPORTED_ITEM
#define DEP QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH
#define COD QWHEIF_ERR_UNSUPPORTED_CODEC

static const NegativeCase kCases[] = {
    /* raw input and top-level structure */
    { "negative/empty.bin", 0, ARG, ARG, "empty input" },
    { "negative/tiny.bin", 0, ARG, ARG, "input shorter than a box header" },
    { "negative/garbage.bin", 0, TRC, TRC, "garbage first box size" },
    { "negative/trunc_ftyp.avif", 0, TRC, TRC, "truncated ftyp" },
    { "negative/trunc_meta.avif", 0, TRC, TRC, "truncated meta" },
    { "negative/trunc_mdat.avif", 0, TRC, TRC, "truncated mdat" },
    { "negative/trailing_bytes.avif", 0, TRC, TRC, "trailing bytes" },
    { "negative/bad_box_size.avif", 0, MAL, MAL, "box size below header" },
    { "negative/no_ftyp.avif", 0, MAL, MAL, "missing ftyp" },
    { "negative/bad_brand.avif", 0, MAL, MAL, "unknown brands" },
    { "negative/no_meta.avif", 0, MAL, MAL, "missing meta" },
    { "negative/no_mdat.avif", 0, MAL, MAL, "missing mdat/idat" },
    { "negative/bad_meta_version.avif", 0, MAL, MAL, "meta version 2" },
    { "negative/bad_hdlr.avif", 0, MAL, MAL, "handler not pict" },
    { "negative/no_iinf.avif", 0, MAL, MAL, "missing iinf" },
    { "negative/no_iprp.avif", 0, MAL, MAL, "missing iprp" },
    { "negative/no_iloc.avif", 0, MAL, MAL, "missing iloc" },
    { "negative/no_hdlr.avif", 0, MAL, MAL, "missing hdlr" },
    { "negative/empty_iinf.avif", 1, MAL, MAL, "iinf entry count 0" },
    /* primary item */
    { "negative/missing_pitm.avif", 0, PRI, PRI, "no pitm" },
    { "negative/duplicate_pitm.avif", 1, MAL, MAL, "two pitm boxes" },
    { "negative/primary_missing.avif", 1, PRI, PRI, "pitm id not declared" },
    /* references and property associations */
    { "negative/bad_iref_target.avif", 1, REF, REF, "iref target missing" },
    { "negative/bad_iref_from.avif", 1, REF, REF, "iref source missing" },
    { "negative/bad_ipma_prop.avif", 1, REF, REF, "ipma property index out of range" },
    { "negative/bad_ipma_item.avif", 1, REF, REF, "ipma item missing" },
    { "negative/bad_ipma_flag.avif", 1, MAL, MAL, "ipma reserved flags set" },
    /* item locations */
    { "negative/iloc_oob.avif", 1, MAL, MAL, "extent beyond input" },
    { "negative/iloc_no_extents.avif", 1, OK, MAL, "primary item has no extents" },
    { "negative/iloc_ext_ref.avif", 1, REF, REF, "external data reference" },
    { "negative/iloc_method2.avif", 1, ITM, ITM, "construction method 2" },
    { "negative/iloc_bad_size.avif", 1, MAL, MAL, "invalid iloc field size" },
    { "negative/protected_item.avif", 1, ITM, ITM, "protected item" },
    /* properties */
    { "negative/missing_ispe.avif", 1, OK, MIS, "ispe not associated" },
    { "negative/missing_av1c.avif", 1, OK, MIS, "av1C not associated" },
    { "negative/missing_hvcc.heic", 1, OK, MIS, "hvcC not associated" },
    { "negative/bad_ispe_zero.avif", 1, PRP, PRP, "ispe zero dimension" },
    { "negative/ispe_mismatch.avif", 1, OK, PRP, "ispe differs from bitstream" },
    { "negative/bad_av1c_marker.avif", 1, PRP, PRP, "av1C marker bit" },
    { "negative/bad_av1c_version.avif", 1, PRP, PRP, "av1C version" },
    { "negative/av1c_chroma_mismatch.avif", 1, OK, PRP, "av1C chroma differs from bitstream" },
    { "negative/bad_hvcc_version.heic", 1, PRP, PRP, "hvcC configurationVersion" },
    { "negative/hvcc_trunc_array.heic", 1, PRP, PRP, "hvcC NAL array truncated" },
    { "negative/avif_pixi_10bit.avif", 1, OK, DEP, "pixi bit depth 10" },
    { "negative/bad_irot.avif", 1, PRP, PRP, "irot reserved bits" },
    { "negative/bad_imir.avif", 1, PRP, PRP, "imir reserved bit" },
    { "negative/bad_clap_den.avif", 1, PRP, PRP, "clap zero denominator" },
    { "negative/clap_oob.avif", 1, OK, PRP, "clap outside image" },
    { "negative/clap_nonintegral.avif", 1, OK, COD, "non-integral clap" },
    { "negative/duplicate_ispe.avif", 1, PRP, PRP, "two ispe properties" },
    { "negative/unknown_essential.avif", 1, ITM, ITM, "unknown essential property" },
    /* codec payloads */
    { "negative/avif_trunc_payload.avif", 1, OK, TRC, "truncated AV1 OBU stream" },
    { "negative/heic_trunc_nal.heic", 1, OK, TRC, "truncated HEVC NAL length" },
    { "negative/tenbit.avif", 1, OK, DEP, "10-bit AVIF (libaom)" },
    { "negative/hevc_10bit.heic", 1, OK, DEP, "10-bit HEIC (x265)" },
    { "negative/hevc_444.heic", 1, OK, COD, "4:4:4 HEIC (x265)" },
    { "negative/hevc_pslice.heic", 1, OK, COD, "P-slice HEIC (x265)" },
    { "negative/hevc_two_pictures.heic", 1, OK, COD, "two-picture HEIC (x265)" },
};

static void check_cleared(const QwHeifDecodedImage *image, const char *file)
{
    CHECK(image->rgb == NULL && image->planes[0] == NULL &&
              image->planes[1] == NULL && image->planes[2] == NULL &&
              image->width == 0u && image->height == 0u,
          "%s: failed decode leaves cleared image", file);
}

static void check_case(const NegativeCase *nc)
{
    size_t size = 0;
    uint8_t *data = test_read_file(nc->file, &size);
    QwHeifFile file;
    QwHeifDecodedImage image;
    QwHeifStatus status;
    int probe;
    const char *name = nc->file;

    CHECK(data != NULL, "%s: readable", name);
    if (!data) return;
    probe = qwheif_probe(data, size);
    CHECK(probe == nc->probe, "%s: probe %d expected %d", name, probe,
          nc->probe);

    qwheif_file_init(&file);
    status = qwheif_parse(data, size, &file);
    CHECK(status == nc->parse_status, "%s: parse %d (%s) expected %d (%s)",
          name, (int)status, qwheif_status_string(status),
          (int)nc->parse_status, qwheif_status_string(nc->parse_status));
    if (status == QWHEIF_OK) {
        const QwHeifItem *primary = qwheif_primary_item(&file);
        CHECK(primary != NULL, "%s: parsed primary", name);
        if (primary) {
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, primary->id, NULL, &image);
            CHECK(status == nc->decode_status,
                  "%s: decode_item %d (%s) expected %d (%s)", name, (int)status,
                  qwheif_status_string(status), (int)nc->decode_status,
                  qwheif_status_string(nc->decode_status));
            if (status != QWHEIF_OK) check_cleared(&image, name);
            qwheif_image_free(&image);
        }
    } else {
        CHECK(file.items == NULL && file.item_count == 0u,
              "%s: failed parse leaves empty file", name);
    }
    qwheif_file_free(&file);

    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, NULL, &image);
    CHECK(status == nc->decode_status,
          "%s: decode %d (%s) expected %d (%s)", name, (int)status,
          qwheif_status_string(status), (int)nc->decode_status,
          qwheif_status_string(nc->decode_status));
    if (status != QWHEIF_OK) check_cleared(&image, name);
    qwheif_image_free(&image);

    free(data);
}

void test_group_negative(void)
{
    size_t index;
    size_t failures_before = (size_t)g_failures;
    for (index = 0; index < sizeof(kCases) / sizeof(kCases[0]); ++index)
        check_case(&kCases[index]);
    printf("negative cases: %u run, %u failed checks\n",
           (unsigned)(sizeof(kCases) / sizeof(kCases[0])),
           (unsigned)((size_t)g_failures - failures_before));
}
