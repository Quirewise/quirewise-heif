#!/usr/bin/env python3
"""Independent reference image transforms for quirewise-heif fixture
generation: 90/180/270 degree rotation, mirroring, cropping and YUV plane
handling.  Pure Python (standard library only); used by
tools/make_fixtures.py to compute expected pixels from the committed known
reference RGB/YUV files."""
def rgb_rotate(src, w, h, angle):
    if angle == 90:
        ow, oh = h, w
    elif angle == 180:
        ow, oh = w, h
    else:
        ow, oh = h, w
    dst = bytearray(ow * oh * 3)
    for y in range(oh):
        for x in range(ow):
            if angle == 90:
                sx, sy = w - 1 - y, x
            elif angle == 180:
                sx, sy = w - 1 - x, h - 1 - y
            else:
                sx, sy = y, h - 1 - x
            si = (sy * w + sx) * 3
            di = (y * ow + x) * 3
            dst[di:di + 3] = src[si:si + 3]
    return bytes(dst), ow, oh


def rgb_mirror(src, w, h, axis):
    dst = bytearray(len(src))
    for y in range(h):
        for x in range(w):
            sx = w - 1 - x if axis == 0 else x
            sy = y if axis == 0 else h - 1 - y
            si = (sy * w + sx) * 3
            di = (y * w + x) * 3
            dst[di:di + 3] = src[si:si + 3]
    return bytes(dst), w, h


def rgb_crop(src, w, h, left, top, cw, ch):
    dst = bytearray(cw * ch * 3)
    for y in range(ch):
        si = ((top + y) * w + left) * 3
        di = y * cw * 3
        dst[di:di + cw * 3] = src[si:si + cw * 3]
    return bytes(dst), cw, ch


def split_yuv(data, w, h, fmt):
    if fmt == "yuv420p":
        cw, ch = w // 2, h // 2
        y = data[:w * h]
        u = data[w * h:w * h + cw * ch]
        v = data[w * h + cw * ch:w * h + 2 * cw * ch]
        return [(y, w, h), (u, cw, ch), (v, cw, ch)]
    size = w * h
    return [(data[i * size:(i + 1) * size], w, h) for i in range(3)]


def join_yuv(planes):
    return b"".join(plane for plane, _, _ in planes)


def plane_rotate(src, w, h, angle):
    if angle == 180:
        ow, oh = w, h
    elif angle == 90:
        ow, oh = h, w
    else:
        ow, oh = h, w
    dst = bytearray(ow * oh)
    for y in range(oh):
        for x in range(ow):
            if angle == 90:
                sx, sy = w - 1 - y, x
            elif angle == 180:
                sx, sy = w - 1 - x, h - 1 - y
            else:
                sx, sy = y, h - 1 - x
            dst[y * ow + x] = src[sy * w + sx]
    return bytes(dst), ow, oh


def plane_mirror(src, w, h, axis):
    dst = bytearray(w * h)
    for y in range(h):
        for x in range(w):
            sx = w - 1 - x if axis == 0 else x
            sy = y if axis == 0 else h - 1 - y
            dst[y * w + x] = src[sy * w + sx]
    return bytes(dst)


def plane_crop(src, w, h, left, top, cw, ch):
    dst = bytearray(cw * ch)
    for y in range(ch):
        si = (top + y) * w + left
        dst[y * cw:(y + 1) * cw] = src[si:si + cw]
    return bytes(dst)


def yuv_apply(data, w, h, fmt, ops):
    """Apply ops [('clap', left, top, cw, ch), ('irot', angle), ('imir', axis)]
    to a YUV image described by fmt ('yuv420p', 'yuv444p', 'gbrp')."""
    planes = split_yuv(data, w, h, fmt)
    subsampled = fmt == "yuv420p"
    for op in ops:
        name = op[0]
        if name == "clap":
            _, left, top, cw, ch = op
            new = []
            for index, (plane, pw, ph) in enumerate(planes):
                if subsampled and index > 0:
                    l, t, c, d = left // 2, top // 2, cw // 2, ch // 2
                else:
                    l, t, c, d = left, top, cw, ch
                new.append((plane_crop(plane, pw, ph, l, t, c, d), c, d))
            planes = new
        elif name == "irot":
            angle = op[1]
            planes = [plane_rotate(p, pw, ph, angle) for p, pw, ph in planes]
        elif name == "imir":
            axis = op[1]
            planes = [(plane_mirror(p, pw, ph, axis), pw, ph)
                      for p, pw, ph in planes]
    return join_yuv(planes)


def rgb_apply(data, w, h, ops):
    for op in ops:
        if op[0] == "clap":
            _, left, top, cw, ch = op
            data, w, h = rgb_crop(data, w, h, left, top, cw, ch)
        elif op[0] == "irot":
            data, w, h = rgb_rotate(data, w, h, op[1])
        elif op[0] == "imir":
            data, w, h = rgb_mirror(data, w, h, op[1])
    return data, w, h
