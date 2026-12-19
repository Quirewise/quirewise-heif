#!/usr/bin/env python3
"""Generate deterministic synthetic and negative fixtures for quirewise-heif.

Reads the committed known fixtures in tests/data/known and, when --external
points at a directory of independent inputs, repacks independent x265/libaom
samples into HEIF containers.  Writes:

  tests/data/synthetic/   multi-item, grid/overlay, variant (v1/v3), idat,
                          multi-extent, orientation/clean-aperture and
                          extra-property fixtures
  tests/data/negative/    malformed, truncated, unsupported and boundary
                          fixtures with documented expected status codes

Only the Python standard library is used; no external codec or library is
imported or executed.  Hand-built containers follow ISO/IEC 14496-12 and
ISO/IEC 23008-12 layouts; expected pixels are computed independently from the
committed reference RGB/YUV files.

Usage:
  python tools/make_fixtures.py [--known DIR] [--synthetic DIR]
                                [--negative DIR] [--external DIR]
"""
import argparse
import os
import struct
import sys

sys.dont_write_bytecode = True

from heif_fixture_lib import (
    build_container,
    build_single,
    canonical_assoc,
    canonical_props,
    find_nested,
    find_top,
    known,
    make_auxc,
    make_clap,
    make_imir,
    make_irot,
    make_ispe,
    make_pixi,
    patch,
    repack_hevc_heic,
    single_item,
)
from heif_fixture_image import rgb_apply, yuv_apply

DEFAULT_KNOWN = "tests/data/known"
DEFAULT_SYNTHETIC = "tests/data/synthetic"
DEFAULT_NEGATIVE = "tests/data/negative"


def write_file(directory, name, data):
    os.makedirs(directory, exist_ok=True)
    path = os.path.join(directory, name)
    with open(path, "wb") as handle:
        handle.write(data)
    return path


def generate_synthetic(known_dir, out_dir):
    plain = known(known_dir, "avif_plain_32x24.avif", "avif")
    aom444 = known(known_dir, "avif_aom444_64x48.avif", "avif")
    intra = known(known_dir, "heic_intra_32x24.heic", "heic")
    rows = known(known_dir, "heic_rows_128x96.heic", "heic")
    generated = []

    # ---- multi-item AVIF: primary + thumbnail + auxiliary + Exif ----------
    props = [
        ("ispe", plain["ispe"]),                    # 1 32x24
        ("pixi", plain["pixi"]),                    # 2
        ("colr", plain["colr"]),                    # 3
        ("av1C", plain["codec"]),                   # 4
        ("ispe", aom444["ispe"]),                   # 5 64x48
        ("colr", aom444["colr"]),                   # 6
        ("av1C", aom444["codec"]),                  # 7
        ("auxC", make_auxc()),                      # 8
        ("ispe", plain["ispe"]),                    # 9 32x24
        ("av1C", plain["codec"]),                   # 10
    ]
    assoc = {
        1: [(1, True), (2, False), (3, True), (4, True)],
        2: [(5, True), (2, False), (6, True), (7, True)],
        3: [(9, True), (8, False), (10, True), (2, False)],
        4: [],
    }
    items = [
        {"id": 1, "type": "av01", "name": "Primary", "payload": plain["payload"]},
        {"id": 2, "type": "av01", "name": "Thumb", "payload": aom444["payload"]},
        {"id": 3, "type": "av01", "name": "Alpha", "payload": plain["payload"]},
        {"id": 4, "type": "Exif", "name": "Exif", "payload": None},
    ]
    refs = [("thmb", 2, [1]), ("auxl", 3, [1]), ("cdsc", 4, [1])]
    generated.append(("multi_avif.avif",
                      build_container("avif", items, props, assoc, refs=refs)))

    # ---- multi-item HEIC ---------------------------------------------------
    props = [
        ("ispe", intra["ispe"]),        # 1 32x24
        ("hvcC", intra["codec"]),       # 2
        ("ispe", rows["ispe"]),         # 3 128x96
        ("hvcC", rows["codec"]),        # 4
        ("auxC", make_auxc()),          # 5
        ("ispe", intra["ispe"]),        # 6
        ("hvcC", intra["codec"]),       # 7
    ]
    assoc = {
        1: [(1, True), (2, True)],
        2: [(3, True), (4, True)],
        3: [(6, True), (5, False), (7, True)],
        4: [],
    }
    items = [
        {"id": 1, "type": "hvc1", "name": "Primary", "payload": intra["payload"]},
        {"id": 2, "type": "hvc1", "name": "Thumb", "payload": rows["payload"]},
        {"id": 3, "type": "hvc1", "name": "Alpha", "payload": intra["payload"]},
        {"id": 4, "type": "Exif", "name": "Exif", "payload": None},
    ]
    generated.append(("multi_heic.heic",
                      build_container("heic", items, props, assoc, refs=refs)))

    # ---- derived image items: grid and overlay ----------------------------
    def derived(kind_primary, width, height):
        codec_name = "av1C"
        props = [
            ("ispe", make_ispe(width, height)),          # 1
            ("ispe", plain["ispe"]),                     # 2
            (codec_name, plain["codec"]),                # 3
            ("ispe", aom444["ispe"]),                    # 4
            (codec_name, aom444["codec"]),               # 5
        ]
        assoc = {
            1: [(1, True)],
            2: [(2, True), (3, True)],
            3: [(4, True), (5, True)],
        }
        items = [
            {"id": 1, "type": kind_primary, "name": "Derived", "payload": None},
            {"id": 2, "type": "av01", "name": "Tile0", "payload": plain["payload"]},
            {"id": 3, "type": "av01", "name": "Tile1", "payload": aom444["payload"]},
        ]
        refs = [("dimg", 1, [2, 3])]
        return build_container("avif", items, props, assoc, refs=refs)

    generated.append(("grid_primary.avif", derived("grid", 96, 72)))
    generated.append(("iovl_primary.avif", derived("iovl", 96, 72)))

    # ---- container syntax variants: pitm v1, infe v3, iloc v2, iref v1,
    #      ipma v1/flags 1 and base_offset_size 4 ---------------------------
    props = [
        ("ispe", plain["ispe"]),        # 1
        ("pixi", plain["pixi"]),        # 2
        ("colr", plain["colr"]),        # 3
        ("av1C", plain["codec"]),       # 4
        ("ispe", aom444["ispe"]),       # 5
        ("colr", aom444["colr"]),       # 6
        ("av1C", aom444["codec"]),      # 7
    ]
    assoc = {
        1: [(1, True), (2, False), (3, True), (4, True)],
        2: [(5, True), (2, False), (6, True), (7, True)],
    }
    items = [
        {"id": 1, "type": "av01", "name": "Primary", "payload": plain["payload"]},
        {"id": 2, "type": "av01", "name": "Thumb", "payload": aom444["payload"]},
    ]
    generated.append(("variant_v1v3.avif", build_container(
        "avif", items, props, assoc, refs=[("thmb", 2, [1])],
        pitm_version=1, infe_version=3, iinf_version=1, iloc_version=2,
        base_offset_size=4, ipma_version=1, ipma_flags=1, iref_version=1)))

    # ---- payload stored in idat (construction method 1) --------------------
    generated.append(("idat_avif.avif", build_container(
        "avif", single_item(plain), canonical_props(plain),
        canonical_assoc(canonical_props(plain)), storage="idat",
        iloc_version=1)))

    # ---- non-essential unknown property is ignored -------------------------
    base_props = canonical_props(plain)
    generated.append(("unknown_nonessential.avif", build_container(
        "avif", single_item(plain), base_props, canonical_assoc(base_props),
        extra_props=[("abcd", b"\x01\x02\x03\x04")],
        assoc_append={1: [(len(base_props) + 1, False)]})))

    # ---- item payload split across two contiguous extents ------------------
    split_item = {"id": 1, "type": "av01", "name": "Color",
                  "payload": plain["payload"], "split": True}
    split_props = canonical_props(plain)
    generated.append(("multi_extent_avif.avif", build_container(
        "avif", [split_item], split_props, canonical_assoc(split_props))))

    # ---- orientation and clean-aperture fixtures ---------------------------
    base_cases = [
        # (kind, desc, base_fixture_name, yuv_format, ops, name_suffix)
        ("avif", plain, "avif_plain_32x24.avif", "gbrp", [
            ("orient_avif_irot90", [("irot", make_irot(90))], [("irot", 90)], 90, 0, 0),
            ("orient_avif_irot180", [("irot", make_irot(180))], [("irot", 180)], 180, 0, 0),
            ("orient_avif_irot270", [("irot", make_irot(270))], [("irot", 270)], 270, 0, 0),
            ("orient_avif_imir0", [("imir", make_imir(0))], [("imir", 0)], 0, 1, 0),
            ("orient_avif_imir1", [("imir", make_imir(1))], [("imir", 1)], 0, 2, 0),
            ("orient_avif_clap_center", [("clap", make_clap(16, 12))],
             [("clap", 8, 6, 16, 12)], 0, 0, 1),
            ("orient_avif_clap_offset", [("clap", make_clap(16, 12, 4, -2))],
             [("clap", 12, 4, 16, 12)], 0, 0, 1),
            ("orient_avif_combo",
             [("clap", make_clap(16, 12, 4, -2)), ("irot", make_irot(90)),
              ("imir", make_imir(0))],
             [("clap", 12, 4, 16, 12), ("irot", 90), ("imir", 0)], 90, 1, 1),
        ]),
        ("heic", intra, "heic_intra_32x24.heic", "yuv420p", [
            ("orient_heic_irot90", [("irot", make_irot(90))], [("irot", 90)], 90, 0, 0),
            ("orient_heic_irot180", [("irot", make_irot(180))], [("irot", 180)], 180, 0, 0),
            ("orient_heic_irot270", [("irot", make_irot(270))], [("irot", 270)], 270, 0, 0),
            ("orient_heic_imir0", [("imir", make_imir(0))], [("imir", 0)], 0, 1, 0),
            ("orient_heic_imir1", [("imir", make_imir(1))], [("imir", 1)], 0, 2, 0),
            ("orient_heic_clap_center", [("clap", make_clap(16, 12))],
             [("clap", 8, 6, 16, 12)], 0, 0, 1),
            ("orient_heic_combo",
             [("clap", make_clap(16, 12)), ("irot", make_irot(90)),
              ("imir", make_imir(1))],
             [("clap", 8, 6, 16, 12), ("irot", 90), ("imir", 1)], 90, 2, 1),
        ]),
    ]
    for kind, desc, base_name, yuv_fmt, cases in base_cases:
        for name, props_add, ops, rotation, mirror_mode, clap in cases:
            props = canonical_props(desc, transforms=props_add)
            assoc = canonical_assoc(props)
            data = build_container(kind, single_item(desc), props, assoc)
            generated.append((name + "." + ("avif" if kind == "avif" else "heic"), data))
            rgb, rw, rh = rgb_apply(desc["rgb"], desc["width"], desc["height"], ops)
            yuv = yuv_apply(desc["yuv"], desc["width"], desc["height"], yuv_fmt, ops)
            generated.append((name + ".rgb24", rgb))
            generated.append((name + ".yuv", yuv))
            generated.append((name + ".meta", (
                "%s %d %d %d %d %d\n" % (base_name, rw, rh, rotation, mirror_mode, clap)
            ).encode("ascii")))
        # yuv format lookup is consumed by the test through the base name's
        # known-table row; also record it next to the orientation fixtures.
    write_orientation_manifest(out_dir, base_cases)

    for name, data in generated:
        write_file(out_dir, name, data)
    return [name for name, _ in generated]


def write_orientation_manifest(out_dir, base_cases):
    lines = ["# name yuv_format base_fixture rotations mirror clap"]
    for kind, desc, base_name, yuv_fmt, cases in base_cases:
        for name, props_add, ops, rotation, mirror_mode, clap in cases:
            lines.append("%s %s %s %d %d %d" % (
                name, yuv_fmt, base_name, rotation, mirror_mode, clap))
    write_file(out_dir, "ORIENTATION.tsv", ("\n".join(lines) + "\n").encode("utf-8"))


def generate_negative(known_dir, out_dir, external_dir):
    plain = known(known_dir, "avif_plain_32x24.avif", "avif")
    intra = known(known_dir, "heic_intra_32x24.heic", "heic")
    generated = []

    def add(name, data):
        generated.append((name, data))

    valid_avif = build_single(plain)
    valid_heic = build_single(intra)

    # ---- raw / truncation / top-level structure ----------------------------
    add("empty.bin", b"")
    add("tiny.bin", b"QUIR")
    add("garbage.bin", b"QUIREWISE not a heif file at all" + b"\x00" * 8)
    add("trunc_ftyp.avif", valid_avif[:16])
    top_meta = find_top(valid_avif, "meta")
    add("trunc_meta.avif", valid_avif[:top_meta[0] + 20])
    add("trunc_mdat.avif", valid_avif[:-5])
    add("trailing_bytes.avif", valid_avif + b"\x00\x00\x00")
    ftyp = find_top(valid_avif, "ftyp")
    add("bad_box_size.avif", patch(valid_avif, ftyp[0], struct.pack(">I", 4)))
    add("no_ftyp.avif", valid_avif[ftyp[1]:])
    add("bad_brand.avif", build_single(
        plain, ftyp_override=("xxxx", ["xxxx", "yyyy"])))
    meta_bounds = find_top(valid_avif, "meta")
    mdat_bounds = find_top(valid_avif, "mdat")
    ftyp_only = valid_avif[:meta_bounds[0]]
    add("no_meta.avif", ftyp_only + valid_avif[mdat_bounds[0]:])
    add("no_mdat.avif", valid_avif[:mdat_bounds[0]])
    add("bad_meta_version.avif", build_single(plain, meta_version=2))
    add("bad_hdlr.avif", build_single(plain, handler="vide"))
    add("no_iinf.avif", build_single(plain, omit=("iinf",)))
    add("no_iprp.avif", build_single(plain, omit=("iprp",)))
    add("no_iloc.avif", build_single(plain, omit=("iloc",)))
    add("no_hdlr.avif", build_single(plain, omit=("hdlr",)))
    add("empty_iinf.avif", build_single(plain, iinf_count=0))

    # ---- primary item ------------------------------------------------------
    add("missing_pitm.avif", build_single(plain, omit=("pitm",)))
    add("duplicate_pitm.avif", build_single(plain, dup_pitm=True))
    add("primary_missing.avif", build_single(plain, pitm_id=9))

    # ---- references and associations ---------------------------------------
    add("bad_iref_target.avif", build_single(
        plain, refs=[("thmb", 1, [9])]))
    add("bad_iref_from.avif", build_single(
        plain, refs=[("thmb", 9, [1])]))
    base_props = canonical_props(plain)
    add("bad_ipma_prop.avif", build_single(
        plain, assoc_override={1: [(1, True), (2, False), (3, True),
                                   (4, True), (9, True)]}))
    add("bad_ipma_item.avif", build_single(
        plain, ipma_entries_override=[(9, [(1, True)]), (1, [(1, True)])]))
    add("bad_ipma_flag.avif", patch(
        valid_avif, find_nested(valid_avif, "meta", "iprp", "ipma")[1] + 3,
        b"\x02"))

    # ---- item location -----------------------------------------------------
    add("iloc_oob.avif", build_single(plain, iloc_override={"length_delta": 100}))
    add("iloc_no_extents.avif", build_single(plain, iloc_override={"extent_count_zero": True}))
    add("iloc_ext_ref.avif", build_single(plain, iloc_override={"data_ref": 1}))
    add("iloc_method2.avif", build_single(
        plain, iloc_version=1, iloc_override={"method": 2}))
    add("iloc_bad_size.avif", patch(
        valid_avif, find_nested(valid_avif, "meta", "iloc")[1] + 4, b"\x24"))
    add("protected_item.avif", build_single(plain, infe_protection=1))

    # ---- properties --------------------------------------------------------
    def with_prop(key, payload):
        props = list(canonical_props(plain))
        replaced = False
        for index, (typ, _) in enumerate(props):
            if typ == key:
                props[index] = (typ, payload)
                replaced = True
        if not replaced:
            props.append((key, payload))
        return build_single(plain, props_override=props)

    add("missing_ispe.avif", build_single(plain, include=("pixi", "colr", "codec")))
    add("missing_av1c.avif", build_single(plain, include=("ispe", "pixi", "colr")))
    add("missing_hvcc.heic", build_single(
        intra, include=("ispe",), props_override=[("ispe", intra["ispe"])],
        assoc_override={1: [(1, True)]}))
    add("bad_ispe_zero.avif", with_prop("ispe", make_ispe(0, 24)))
    add("ispe_mismatch.avif", with_prop("ispe", make_ispe(48, 24)))
    add("bad_av1c_marker.avif", with_prop(
        "av1C", bytes([plain["codec"][0] ^ 0x80]) + plain["codec"][1:]))
    add("bad_av1c_version.avif", with_prop(
        "av1C", bytes([0x82]) + plain["codec"][1:]))
    add("av1c_chroma_mismatch.avif", with_prop("av1C", bytes([0x81, 0x00, 0x0C, 0x00])))
    add("bad_hvcc_version.heic", build_single(
        intra, props_override=[("ispe", intra["ispe"]),
                               ("hvcC", bytes([2]) + intra["codec"][1:])],
        assoc_override={1: [(1, True), (2, True)]}))
    add("hvcc_trunc_array.heic", build_single(
        intra, props_override=[("ispe", intra["ispe"]),
                               ("hvcC", intra["codec"][:-6])],
        assoc_override={1: [(1, True), (2, True)]}))
    add("avif_pixi_10bit.avif", with_prop("pixi", make_pixi((10, 10, 10))))
    add("bad_irot.avif", build_single(
        plain, transforms=[("irot", b"\x04")]))
    add("bad_imir.avif", build_single(
        plain, transforms=[("imir", b"\x02")]))
    add("bad_clap_den.avif", build_single(
        plain, transforms=[("clap", make_clap(16, 12, width_d=0))]))
    add("clap_oob.avif", build_single(
        plain, transforms=[("clap", make_clap(16, 12, 10, 0))]))
    add("clap_nonintegral.avif", build_single(
        plain, transforms=[("clap", make_clap(31, 12, width_d=2))]))
    add("duplicate_ispe.avif", build_single(
        plain, props_override=canonical_props(plain) + [("ispe", plain["ispe"])],
        assoc_override={1: [(1, True), (2, False), (3, True), (4, True),
                            (5, True)]}))
    add("unknown_essential.avif", build_single(
        plain, extra_props=[("abcd", b"\x00\x00\x00\x00")],
        assoc_append={1: [(len(base_props) + 1, True)]}))

    # ---- truncated codec payloads -----------------------------------------
    add("avif_trunc_payload.avif", build_single(
        plain, payload=plain["payload"][:len(plain["payload"]) // 2]))
    add("heic_trunc_nal.heic", build_single(
        intra, payload=struct.pack(">I", 0x00020000) + b"\x40\x01\x00\x00"))

    # ---- external independent samples -------------------------------------
    ext_files = {
        "tenbit.avif": "tenbit.avif",
        "hevc_10bit.heic": "unsupported_10bit.hevc",
        "hevc_444.heic": "unsupported_444.hevc",
        "hevc_pslice.heic": "unsupported_p_slice.hevc",
        "hevc_two_pictures.heic": "unsupported_two_pictures.hevc",
    }
    for target, source in ext_files.items():
        source_path = os.path.join(external_dir, source) if external_dir else ""
        if not external_dir:
            print("warning: --external not given; skipping %s" % target,
                  file=sys.stderr)
            continue
        if not os.path.exists(source_path):
            print("warning: external input missing: %s" % source_path,
                  file=sys.stderr)
            continue
        if source.endswith(".avif"):
            add(target, open(source_path, "rb").read())
        else:
            add(target, repack_hevc_heic(open(source_path, "rb").read()))

    for name, data in generated:
        write_file(out_dir, name, data)
    return [name for name, _ in generated]


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--known", default=DEFAULT_KNOWN)
    parser.add_argument("--synthetic", default=DEFAULT_SYNTHETIC)
    parser.add_argument("--negative", default=DEFAULT_NEGATIVE)
    parser.add_argument("--external", default=None,
                        help="directory with independent AVIF/HEVC inputs")
    args = parser.parse_args(argv[1:])

    synthetic = generate_synthetic(args.known, args.synthetic)
    negative = generate_negative(args.known, args.negative, args.external)
    print("synthetic: %d files" % len(synthetic))
    print("negative: %d files" % len(negative))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
