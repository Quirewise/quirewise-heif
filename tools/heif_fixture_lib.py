#!/usr/bin/env python3
"""Shared helpers for quirewise-heif fixture generation.

Low-level ISOBMFF/HEIF container builder, known-fixture extraction, independent
image transforms and independent x265 HEVC repacking.  Used by
tools/make_fixtures.py; only the Python standard library is required.
"""
import os
import struct


def u16(data, off=0):
    return struct.unpack(">H", data[off:off + 2])[0]


def u32(data, off=0):
    return struct.unpack(">I", data[off:off + 4])[0]


def i32(data, off=0):
    return struct.unpack(">i", data[off:off + 4])[0]


def box(typ, payload):
    typ = typ.encode("latin1") if isinstance(typ, str) else typ
    return struct.pack(">I4s", 8 + len(payload), typ) + payload


def fullbox(typ, version, flags, payload):
    return box(typ, bytes([version]) + flags.to_bytes(3, "big") + payload)


def iter_boxes(data, start, end):
    pos = start
    while pos + 8 <= end:
        size, typ = struct.unpack(">I4s", data[pos:pos + 8])
        header = 8
        if size == 1:
            if pos + 16 > end:
                break
            size = struct.unpack(">Q", data[pos + 8:pos + 16])[0]
            header = 16
        elif size == 0:
            size = end - pos
        if size < header or pos + size > end:
            break
        yield typ, pos + header, pos + size
        pos += size


def read_uint(data, off, width):
    value = 0
    for index in range(width):
        value = (value << 8) | data[off + index]
    return value, off + width


def find_top(data, typ):
    typ = typ.encode("latin1") if isinstance(typ, str) else typ
    for t, start, end in iter_boxes(data, 0, len(data)):
        if t == typ:
            return start - 8, end
    return None


def find_nested(data, *path):
    """Return (box_start, payload_start, box_end) for a path like
    ('meta','iprp','ipma')."""
    bounds = (0, len(data))
    for depth, typ in enumerate(path):
        typ = typ.encode("latin1") if isinstance(typ, str) else typ
        found = None
        start = bounds[0]
        end = bounds[1]
        if depth > 0 and path[depth - 1] in ("meta",):
            start += 4  # meta is a FullBox
        for t, payload_start, payload_end in iter_boxes(data, start, end):
            if t == typ:
                # box start = payload_start - header size; header is 8 for all
                # generated boxes (64-bit sizes are not generated).
                found = (payload_start - 8, payload_start, payload_end)
                break
        if not found:
            return None
        bounds = (found[1], found[2])
    return found


def patch(data, offset, replacement):
    out = bytearray(data)
    out[offset:offset + len(replacement)] = replacement
    return bytes(out)


# ---------------------------------------------------------------------------
# Known fixture inspection
# ---------------------------------------------------------------------------


def parse_iloc(data, start, end):
    version = data[start]
    pos = start + 4
    offset_size = data[pos] >> 4
    length_size = data[pos] & 0x0F
    base_size = data[pos + 1] >> 4
    index_size = data[pos + 1] & 0x0F
    pos += 2
    if version == 2:
        count = u32(data, pos)
        pos += 4
    else:
        count = u16(data, pos)
        pos += 2
    entries = {}
    for _ in range(count):
        if version == 2:
            item_id = u32(data, pos)
            pos += 4
        else:
            item_id = u16(data, pos)
            pos += 2
        method = 0
        if version >= 1:
            method = u16(data, pos) & 0x0F
            pos += 2
        data_ref = u16(data, pos)
        pos += 2
        base, pos = read_uint(data, pos, base_size)
        extent_count = u16(data, pos)
        pos += 2
        extents = []
        for _ in range(extent_count):
            if version >= 1 and index_size:
                _, pos = read_uint(data, pos, index_size)
            off, pos = read_uint(data, pos, offset_size)
            length, pos = read_uint(data, pos, length_size)
            extents.append((off, length))
        entries[item_id] = {
            "method": method,
            "base": base,
            "data_ref": data_ref,
            "extents": extents,
        }
    return entries


def load_known(known_dir, name, kind):
    data = open(os.path.join(known_dir, name), "rb").read()
    top = list(iter_boxes(data, 0, len(data)))
    meta = next((s, e) for t, s, e in top if t == b"meta")
    children = list(iter_boxes(data, meta[0] + 4, meta[1]))
    desc = {"kind": kind, "name": name, "file": data}
    props = {}
    prop_list = []
    for typ, start, end in children:
        if typ == b"pitm":
            desc["primary_id"] = u16(data, start + 4) if data[start] == 0 else u32(data, start + 4)
        elif typ == b"iinf":
            version = data[start]
            pos = start + (6 if version == 0 else 8)
            for t2, s2, e2 in iter_boxes(data, pos, end):
                if t2 == b"infe":
                    if data[s2] == 2:
                        desc["item_id"] = u16(data, s2 + 4)
                        desc["item_type"] = data[s2 + 8:s2 + 12].decode("latin1")
                    else:
                        desc["item_id"] = u32(data, s2 + 4)
                        desc["item_type"] = data[s2 + 10:s2 + 14].decode("latin1")
                    break
        elif typ == b"iloc":
            desc["iloc"] = parse_iloc(data, start, end)
        elif typ == b"idat":
            desc["idat"] = (start, end)
        elif typ == b"iprp":
            for t2, s2, e2 in iter_boxes(data, start, end):
                if t2 == b"ipco":
                    for t3, s3, e3 in iter_boxes(data, s2, e2):
                        prop_list.append((t3.decode("latin1"), data[s3:e3]))
                        props[t3.decode("latin1")] = data[s3:e3]
    desc["props"] = prop_list
    desc["prop_map"] = props
    item = desc["iloc"][desc["item_id"]]
    if item["method"] == 0:
        base = data
    else:
        base = data[desc["idat"][0]:desc["idat"][1]]
    chunks = []
    for off, length in item["extents"]:
        start = item["base"] + off
        chunks.append(base[start:start + length])
    desc["payload"] = b"".join(chunks)
    desc["ispe"] = props.get("ispe")
    desc["pixi"] = props.get("pixi")
    desc["colr"] = props.get("colr")
    desc["codec_name"] = "av1C" if kind == "avif" else "hvcC"
    desc["codec"] = props.get(desc["codec_name"])
    desc["width"] = u32(desc["ispe"], 4)
    desc["height"] = u32(desc["ispe"], 8)
    rgb_path = os.path.join(known_dir, name + ".rgb24")
    yuv_path = os.path.join(known_dir, os.path.splitext(name)[0] + ".yuv")
    desc["rgb"] = open(rgb_path, "rb").read()
    desc["yuv"] = open(yuv_path, "rb").read()
    return desc


# ---------------------------------------------------------------------------
# Container builder
# ---------------------------------------------------------------------------

BRANDS = {
    "avif": ("avif", ["avif", "mif1", "miaf"]),
    "heic": ("heic", ["mif1", "heic"]),
}


def make_ispe(width, height):
    # ispe box payload (FullBox): version/flags + width + height
    return b"\x00\x00\x00\x00" + struct.pack(">II", width, height)


def make_pixi(bits=(8, 8, 8)):
    # pixi box payload (FullBox): version/flags + num_channels + bits
    return b"\x00\x00\x00\x00" + bytes([len(bits)]) + bytes(bits)


def make_nclx(primaries, transfer, matrix, full_range):
    value = bytes([0x80 if full_range else 0x00])
    return b"nclx" + struct.pack(">HHH", primaries, transfer, matrix) + value


def make_clap(width, height, hoff=0, voff=0, width_d=1, height_d=1,
              hoff_d=1, voff_d=1):
    return struct.pack(">IIIIiIiI", width, width_d, height, height_d,
                       hoff, hoff_d, voff, voff_d)


def make_irot(angle):
    return bytes([angle // 90])


def make_imir(axis):
    return bytes([axis])


def make_auxc(aux_type="urn:mpeg:mpegB:cicp:systems:auxiliary:alpha"):
    # auxC box payload (FullBox): version/flags + aux_type string
    return b"\x00\x00\x00\x00" + aux_type.encode("latin1") + b"\x00"


def box_hdlr(handler="pict"):
    return fullbox("hdlr", 0, 0, struct.pack(">I", 0) + handler.encode("latin1") +
                   b"\x00" * 12 + b"Quirewise\x00")


def box_pitm(item_id, version=0):
    if version == 0:
        return fullbox("pitm", 0, 0, struct.pack(">H", item_id))
    return fullbox("pitm", 1, 0, struct.pack(">I", item_id))


def box_infe(item, version):
    name = item.get("name", "image").encode("latin1") + b"\x00"
    flags = 1 if item.get("hidden") else 0
    protection = item.get("protection", 0)
    typ = item["type"].encode("latin1")
    if version == 2:
        payload = struct.pack(">HH", item["id"], protection) + typ + name
    else:
        payload = struct.pack(">IH", item["id"], protection) + typ + name
    return fullbox("infe", version, flags, payload)


def box_iinf(items, version=0, count_override=None, infe_version=2):
    count = len(items) if count_override is None else count_override
    head = struct.pack(">H", count & 0xFFFF) if version == 0 else struct.pack(">I", count)
    body = b"".join(box_infe(item, infe_version) for item in items)
    return fullbox("iinf", version, 0, head + body)


def box_iref(refs, version=0):
    body = b""
    for ref_type, from_id, targets in refs:
        if version == 0:
            payload = struct.pack(">HH", from_id, len(targets))
            payload += b"".join(struct.pack(">H", t) for t in targets)
        else:
            payload = struct.pack(">IH", from_id, len(targets))
            payload += b"".join(struct.pack(">I", t) for t in targets)
        body += box(ref_type, payload)
    return fullbox("iref", version, 0, body)


def box_iloc(entries, version=0, base_offset_size=0):
    """entries: list of dicts with id, method, data_ref, base_offset, extents
    (list of (offset, length))."""
    offset_size = 4
    length_size = 4
    positions = []
    for entry in entries:
        for off, length in entry["extents"]:
            if off > 0xFFFFFFFF or length > 0xFFFFFFFF:
                offset_size = 8
                length_size = 8
    head = bytes([(offset_size << 4) | length_size,
                  (base_offset_size << 4) | 0])
    count = len(entries)
    if version == 2:
        payload = head + struct.pack(">I", count)
    else:
        payload = head + struct.pack(">H", count)
    for entry in entries:
        if version == 2:
            payload += struct.pack(">I", entry["id"])
        else:
            payload += struct.pack(">H", entry["id"])
        if version >= 1:
            payload += struct.pack(">H", entry["method"] & 0x0F)
        payload += struct.pack(">H", entry["data_ref"])
        payload += entry["base_offset"].to_bytes(base_offset_size, "big") if base_offset_size else b""
        extents = entry["extents"]
        payload += struct.pack(">H", len(extents))
        for off, length in extents:
            payload += off.to_bytes(offset_size, "big")
            payload += length.to_bytes(length_size, "big")
    return fullbox("iloc", version, 0, payload)


def box_iprp(props, assoc, ipma_version=0, ipma_flags=0,
             ipma_entries_override=None, extra_props=None,
             assoc_append=None, prop_count_override=None):
    all_props = list(props) + list(extra_props or [])
    ipco = b"".join(box(typ, payload) for typ, payload in all_props)
    if ipma_entries_override is not None:
        entries = ipma_entries_override
    else:
        entries = []
        appends = assoc_append or {}
        for item_id in sorted(assoc.keys() | appends.keys()):
            items = list(assoc.get(item_id, [])) + list(appends.get(item_id, []))
            entries.append((item_id, items))
    ipma = b""
    if ipma_version == 1:
        ipma += struct.pack(">I", len(entries))
    else:
        ipma += struct.pack(">I", len(entries))
    for item_id, items in entries:
        ipma += struct.pack(">I" if ipma_version == 1 else ">H", item_id)
        ipma += bytes([len(items)])
        for index, essential in items:
            if ipma_flags & 1:
                value = ((1 if essential else 0) << 15) | (index & 0x7FFF)
                ipma += struct.pack(">H", value)
            else:
                value = ((1 if essential else 0) << 7) | (index & 0x7F)
                ipma += bytes([value])
    iprp = box("ipco", ipco) + fullbox("ipma", ipma_version, ipma_flags, ipma)
    return box("iprp", iprp)


def build_container(kind, items, props, assoc, refs=None, storage="mdat",
                    iloc_version=0, pitm_version=0, infe_version=2,
                    iinf_version=0, ipma_version=0, ipma_flags=0,
                    iref_version=0, base_offset_size=0, handler="pict",
                    meta_version=0, meta_flags=0, pitm_id=None,
                    omit=frozenset(), dup_pitm=False, infe_protection=0,
                    iinf_count=None, iloc_override=None,
                    ipma_entries_override=None, extra_props=None,
                    assoc_append=None, ftyp_override=None,
                    meta_extra=None, extra_top=b"", trailing=b"",
                    assoc_override=None):
    major, compat = ftyp_override if ftyp_override else BRANDS[kind]
    if storage == "idat":
        iloc_version = max(iloc_version, 1)
    if iloc_override:
        if iloc_override.get("method", 0) == 2:
            iloc_version = max(iloc_version, 1)
    if base_offset_size:
        iloc_version = max(iloc_version, 1)
    if any(item["id"] > 0xFFFF for item in items):
        iloc_version = max(iloc_version, 2)
        pitm_version = max(pitm_version, 1)
    if storage == "idat":
        idat_payload = b""
        item_offsets = {}
        for item in items:
            payload = item.get("payload")
            if payload is None:
                item_offsets[item["id"]] = None
                continue
            item_offsets[item["id"]] = (len(idat_payload), payload)
            idat_payload += payload
        mdat_payload = b""
    else:
        mdat_payload = b""
        item_offsets = {}
        for item in items:
            payload = item.get("payload")
            if payload is None:
                item_offsets[item["id"]] = None
                continue
            item_offsets[item["id"]] = (len(mdat_payload), payload)
            mdat_payload += payload

    def assemble(absolute_base):
        iloc_entries = []
        overrides = iloc_override or {}
        for item in items:
            entry = {"id": item["id"], "method": 0, "data_ref": 0,
                     "base_offset": 0, "extents": []}
            located = item_offsets.get(item["id"])
            if located is not None:
                rel, payload = located
                if storage == "idat":
                    entry["method"] = 1
                    entry["base_offset"] = 0
                    entry["extents"] = [(rel, len(payload))]
                elif base_offset_size:
                    entry["base_offset"] = absolute_base + rel
                    entry["extents"] = [(0, len(payload))]
                else:
                    entry["extents"] = [(absolute_base + rel, len(payload))]
                if item.get("split") and entry["extents"]:
                    off, total = entry["extents"][0]
                    if total >= 2:
                        half = total // 2
                        entry["extents"] = [(off, half), (off + half, total - half)]
            if overrides:
                if item["id"] in overrides.get("omit_items", ()):
                    entry["extents"] = []
                else:
                    for key in ("data_ref", "method"):
                        if key in overrides:
                            entry[key] = overrides[key]
                    if overrides.get("extent_count_zero"):
                        entry["extents"] = []
                    if "offset_delta" in overrides and entry["extents"]:
                        off, length = entry["extents"][0]
                        entry["extents"] = [(off + overrides["offset_delta"], length)]
                    if "length_delta" in overrides and entry["extents"]:
                        off, length = entry["extents"][0]
                        entry["extents"] = [(off, length + overrides["length_delta"])]
                    if "extent_length_abs" in overrides and entry["extents"]:
                        off, _ = entry["extents"][0]
                        entry["extents"] = [(off, overrides["extent_length_abs"])]
            if item.get("force_no_extents"):
                entry["extents"] = []
            iloc_entries.append(entry)
        children = []
        if "hdlr" not in omit:
            children.append(box_hdlr(handler))
        if "pitm" not in omit:
            primary = pitm_id if pitm_id is not None else items[0]["id"]
            children.append(box_pitm(primary, pitm_version))
            if dup_pitm:
                children.append(box_pitm(primary, pitm_version))
        if "iloc" not in omit:
            children.append(box_iloc(iloc_entries, iloc_version, base_offset_size))
        if "iinf" not in omit:
            iinf_items = list(items)
            if infe_protection:
                iinf_items = [dict(item, protection=infe_protection) for item in items]
            children.append(box_iinf(iinf_items, iinf_version, iinf_count,
                                     infe_version))
        if refs and "iref" not in omit:
            children.append(box_iref(refs, iref_version))
        if "iprp" not in omit:
            children.append(box_iprp(
                props, assoc if assoc_override is None else assoc_override,
                ipma_version, ipma_flags, ipma_entries_override, extra_props,
                assoc_append))
        if storage == "idat" and "idat" not in omit:
            children.append(box("idat", idat_payload))
        if meta_extra:
            children += meta_extra
        meta_payload = (bytes([meta_version]) +
                        meta_flags.to_bytes(3, "big") + b"".join(children))
        ftyp = box("ftyp", major.encode("latin1") + struct.pack(">I", 0) +
                   b"".join(c.encode("latin1") for c in compat))
        body = ftyp + box("meta", meta_payload)
        if storage == "mdat" and "mdat" not in omit:
            body += box("mdat", mdat_payload)
        return body + extra_top + trailing

    first = assemble(0)
    if storage == "mdat" and "mdat" not in omit:
        mdat_size = 8 + len(mdat_payload)
        payload_offset = len(first) - mdat_size + 8
    else:
        payload_offset = 0
    return assemble(payload_offset)


# ---------------------------------------------------------------------------
# Canonical fixture descriptions
# ---------------------------------------------------------------------------

KNOWN_CACHE = {}


def known(known_dir, name, kind):
    key = (known_dir, name)
    if key not in KNOWN_CACHE:
        KNOWN_CACHE[key] = load_known(known_dir, name, kind)
    return KNOWN_CACHE[key]


def canonical_props(desc, include=("ispe", "pixi", "colr", "codec"),
                    transforms=()):
    props = []
    for key in include:
        if key == "ispe":
            props.append(("ispe", desc["ispe"]))
        elif key == "pixi" and desc["pixi"] is not None:
            props.append(("pixi", desc["pixi"]))
        elif key == "colr" and desc["colr"] is not None:
            props.append(("colr", desc["colr"]))
        elif key == "codec":
            props.append((desc["codec_name"], desc["codec"]))
    for typ, payload in transforms:
        props.append((typ, payload))
    return props


def canonical_assoc(props, item_id=1, extra=()):
    associations = []
    essential_types = {"ispe", "colr", "av1C", "hvcC", "clap", "irot", "imir"}
    for index, (typ, _) in enumerate(props, start=1):
        associations.append((index, typ in essential_types))
    return {item_id: associations + list(extra)}


def single_item(desc, payload=None):
    return [{"id": 1, "type": desc["item_type"], "name": "Color",
             "payload": desc["payload"] if payload is None else payload}]


def build_single(desc, **kwargs):
    include = kwargs.pop("include", ("ispe", "pixi", "colr", "codec"))
    transforms = kwargs.pop("transforms", ())
    props_override = kwargs.pop("props_override", None)
    assoc_override = kwargs.pop("assoc_override", None)
    payload = kwargs.pop("payload", None)
    items_override = kwargs.pop("items_override", None)
    extra_props = kwargs.pop("extra_props", None)
    assoc_append = kwargs.pop("assoc_append", None)
    if props_override is not None:
        props = list(props_override)
    else:
        props = canonical_props(desc, include, transforms)
    if assoc_override is not None:
        assoc = assoc_override
    else:
        assoc = canonical_assoc(props)
    items = items_override if items_override is not None else single_item(desc, payload)
    return build_container(desc["kind"], items, props, assoc,
                           extra_props=extra_props, assoc_append=assoc_append,
                           **kwargs)


# ---------------------------------------------------------------------------
# HEVC Annex-B repacking for independent x265 negative samples
# ---------------------------------------------------------------------------

def split_annexb(data):
    nals = []
    pos = 0
    # locate first start code
    while pos + 3 <= len(data):
        if data[pos] == 0 and data[pos + 1] == 0:
            if data[pos + 2] == 1:
                pos += 3
                break
            if data[pos + 2] == 0 and pos + 4 <= len(data) and data[pos + 3] == 1:
                pos += 4
                break
        pos += 1
    while pos < len(data):
        end = pos
        nxt = len(data)
        while end + 2 < len(data):
            if data[end] == 0 and data[end + 1] == 0:
                if data[end + 2] == 1:
                    nxt = end
                    break
                if end + 3 < len(data) and data[end + 2] == 0 and data[end + 3] == 1:
                    nxt = end
                    break
            end += 1
        nal_end = nxt
        while nal_end > pos and data[nal_end - 1] == 0:
            nal_end -= 1
        if nal_end > pos:
            nals.append(data[pos:nal_end])
        if nxt == len(data):
            break
        if nxt + 3 < len(data) and data[nxt + 2] == 0 and data[nxt + 3] == 1:
            pos = nxt + 4
        else:
            pos = nxt + 3
    return nals


class BitReader:
    def __init__(self, data):
        self.data = data
        self.bitpos = 0

    def bits(self, count):
        value = 0
        for _ in range(count):
            index = self.bitpos >> 3
            shift = 7 - (self.bitpos & 7)
            value = (value << 1) | ((self.data[index] >> shift) & 1)
            self.bitpos += 1
        return value

    def ue(self):
        zeros = 0
        while self.bits(1) == 0:
            zeros += 1
            if zeros > 31:
                raise ValueError("invalid Exp-Golomb code")
        return (1 << zeros) - 1 + (self.bits(zeros) if zeros else 0)


def ebsp_to_rbsp(data):
    out = bytearray()
    zeros = 0
    for byte in data:
        if zeros >= 2 and byte == 3:
            zeros = 0
            continue
        out.append(byte)
        if byte == 0:
            zeros += 1
        else:
            zeros = 0
    return bytes(out)


def hevc_sps_info(nal):
    """Parse the SPS prefix needed for hvcC and ispe: profile_tier_level,
    chroma_format_idc, picture size and bit depths."""
    if len(nal) < 6:
        raise ValueError("SPS too short")
    rbsp = ebsp_to_rbsp(nal[2:])
    br = BitReader(rbsp)
    br.bits(4)          # sps_video_parameter_set_id
    max_sub_layers = br.bits(3)
    br.bits(1)          # sps_temporal_id_nesting_flag
    profile = br.bits(8)
    compat = br.bits(32)
    constraint_hi = br.bits(32)
    constraint_lo = br.bits(16)
    level = br.bits(8)
    if max_sub_layers > 0:
        profile_present = [br.bits(1) for _ in range(max_sub_layers)]
        level_present = [br.bits(1) for _ in range(max_sub_layers)]
        if max_sub_layers < 8:
            for _ in range(max_sub_layers, 8):
                br.bits(2)
        for index in range(max_sub_layers):
            if profile_present[index]:
                br.bits(88)
            if level_present[index]:
                br.bits(8)
    br.ue()  # sps_seq_parameter_set_id
    chroma = br.ue()
    if chroma == 3:
        br.bits(1)  # separate_colour_plane_flag
    width = br.ue()
    height = br.ue()
    if br.bits(1):  # conformance_window_flag
        for _ in range(4):
            br.ue()
    luma_minus8 = br.ue()
    chroma_minus8 = br.ue()
    return {
        "profile": profile, "compat": compat, "constraint_hi": constraint_hi,
        "constraint_lo": constraint_lo, "level": level,
        "chroma": chroma, "width": width, "height": height,
        "bit_depth_luma": 8 + luma_minus8,
        "bit_depth_chroma": 8 + chroma_minus8,
    }


def hevc_build_hvcc(nals):
    vps = next((n for n in nals if ((n[0] >> 1) & 0x3F) == 32), None)
    sps = next((n for n in nals if ((n[0] >> 1) & 0x3F) == 33), None)
    pps = next((n for n in nals if ((n[0] >> 1) & 0x3F) == 34), None)
    if sps is None or pps is None:
        raise ValueError("missing SPS/PPS")
    info = hevc_sps_info(sps)
    header = bytearray(23)
    header[0] = 1
    header[1] = info["profile"]
    header[2:6] = info["compat"].to_bytes(4, "big")
    header[6:10] = info["constraint_hi"].to_bytes(4, "big")
    header[10:12] = info["constraint_lo"].to_bytes(2, "big")
    header[12] = info["level"]
    header[13] = 0xF0
    header[14] = 0x00
    header[15] = 0xFC
    header[16] = 0xFC | (info["chroma"] & 3)
    header[17] = 0xF8 | ((info["bit_depth_luma"] - 8) & 7)
    header[18] = 0xF8 | ((info["bit_depth_chroma"] - 8) & 7)
    header[21] = 0x0F
    arrays = []
    for nal_type, nal in ((32, vps), (33, sps), (34, pps)):
        if nal is None:
            continue
        arrays.append((nal_type, nal))
    header[22] = len(arrays)
    payload = bytes(header)
    for nal_type, nal in arrays:
        payload += bytes([0x80 | nal_type]) + struct.pack(">H", 1)
        payload += struct.pack(">H", len(nal)) + nal
    return payload, info


def repack_hevc_heic(annexb, width=32, height=24):
    nals = split_annexb(annexb)
    hvcc, info = hevc_build_hvcc(nals)
    width = info["width"] or width
    height = info["height"] or height
    payload = b""
    for nal in nals:
        if ((nal[0] >> 1) & 0x3F) in (32, 33, 34):
            continue
        payload += struct.pack(">I", len(nal)) + nal
    props = [("ispe", make_ispe(width, height)), ("hvcC", hvcc)]
    assoc = canonical_assoc(props)
    items = [{"id": 1, "type": "hvc1", "name": "Color", "payload": payload}]
    return build_container("heic", items, props, assoc)
