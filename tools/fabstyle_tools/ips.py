"""IPS patch application (RLE records and extension past the end supported)."""


def apply(base: bytes, patch: bytes) -> bytes:
    """Apply an IPS patch to `base`. Bytes after the EOF marker are ignored."""
    if len(patch) < 5 or patch[:5] != b"PATCH":
        raise ValueError("missing PATCH header")

    buf = bytearray(base)
    n = len(patch)
    i = 5

    while True:
        if i + 3 > n:
            raise ValueError("truncated patch: EOF never reached")
        tag = patch[i:i + 3]
        i += 3
        if tag == b"EOF":
            break

        if i + 2 > n:
            raise ValueError("truncated patch: missing record size")
        size = int.from_bytes(patch[i:i + 2], "big")
        i += 2

        if size == 0:
            if i + 3 > n:
                raise ValueError("truncated patch: incomplete RLE record")
            run = int.from_bytes(patch[i:i + 2], "big")
            data = bytes([patch[i + 2]]) * run
            i += 3
        else:
            if i + size > n:
                raise ValueError("truncated patch: incomplete record data")
            data = patch[i:i + size]
            i += size

        off = int.from_bytes(tag, "big")
        end = off + len(data)
        if end > len(buf):
            buf.extend(b"\x00" * (end - len(buf)))
        buf[off:end] = data

    return bytes(buf)
