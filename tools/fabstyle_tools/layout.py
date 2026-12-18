"""Pictures (BCLIM) inside the game's layout archives (DARC .arc files), as pica textures.

A DARC holds a file table of 12-byte entries (name offset with a folder flag in bit 24, data
offset, size) followed by UTF-16 names. A BCLIM is the texel data, tiled like any PICA texture at
power-of-two size, followed by a 0x28-byte footer whose "imag" block gives the shown size and the
format. The texture's index is its name in the archive (for example "logo.bclim").
"""
import struct

from . import pica

# BCLIM format -> G1T format byte with the same PICA layout
_CLIM_TO_G1T = {9: 0x09, 8: 0x3D, 3: 0x103B}  # RGBA8, RGBA4, LA8


def _pow2(n: int) -> int:
    p = 8
    while p < n:
        p <<= 1
    return p


def files(raw: bytes) -> dict[str, bytes]:
    """name -> data of every file in a DARC archive."""
    if raw[:4] != b"darc":
        raise ValueError("not a DARC archive")
    table = struct.unpack_from("<I", raw, 0x10)[0]
    count = struct.unpack_from("<III", raw, table)[2]
    names = table + count * 12
    out = {}
    for i in range(count):
        name_off, off, size = struct.unpack_from("<III", raw, table + i * 12)
        if name_off >> 24 & 1:
            continue  # folder
        p = names + (name_off & 0xFFFFFF)
        end = p
        while raw[end:end + 2] != b"\0\0":
            end += 2
        out[raw[p:end].decode("utf-16le")] = raw[off:off + size]
    return out


def bclim_texture(name: str, data: bytes) -> pica.Texture | None:
    """The texture of a BCLIM file, or None when its format is not one we draw on."""
    if data[-0x28:-0x24] != b"CLIM" or data[-0x14:-0x10] != b"imag":
        raise ValueError(f"{name} is not a BCLIM picture")
    w, h, fmt = struct.unpack_from("<HHI", data, len(data) - 0x14 + 8)
    if fmt not in _CLIM_TO_G1T:
        return None
    g1t = _CLIM_TO_G1T[fmt]
    pw, ph = _pow2(w), _pow2(h)
    size = pw * ph * pica.G1T_FORMATS[g1t][1] // 8
    if size > len(data) - 0x28:
        raise ValueError(f"{name} is shorter than its size")
    tex = pica.Texture(name, pw, ph, g1t, data[:size])
    tex.top_down = True  # unlike G1T pictures, memory row 0 is the top of the picture
    return tex


def textures(raw: bytes) -> dict[str, pica.Texture]:
    """name -> texture of the pictures of a DARC archive that we can draw on."""
    out = {}
    for name, data in files(raw).items():
        if name.endswith(".bclim"):
            tex = bclim_texture(name, data)
            if tex is not None:
                out[name] = tex
    return out
