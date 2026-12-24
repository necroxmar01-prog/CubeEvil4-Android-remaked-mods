"""Packs room archives: the yz2 encoder (yz2_encode.c, built on first use) and the .das container of a room.

    rebuild(das, body) gives the container `das` (St*/rNNN.das) with its room archive replaced by `body`; every other
    section stays as it is. Checked by unpacking the result again."""
import ctypes
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "motion"))
import yz2  # noqa: E402

_lib = None


def _load():
    global _lib
    if _lib is None:
        so = os.path.join(tempfile.mkdtemp(prefix="yz2_"), "yz2_encode.so")
        subprocess.run([os.environ.get("CC", "cc"), "-O3", "-shared", "-fPIC", "-o", so,
                        os.path.join(HERE, "yz2_encode.c"), "-lm"], check=True)
        _lib = ctypes.CDLL(so)
        _lib.yz2_encode.restype = ctypes.c_size_t
        _lib.yz2_encode.argtypes = [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_size_t]
    return _lib


def pack(body):
    """`body` as a yz2 stream with its text header (packed size, tab, unpacked size, line feed: the discs' form)."""
    out = ctypes.create_string_buffer(len(body) * 2 + 1024)
    n = _load().yz2_encode(bytes(body), len(body), out, len(out))
    assert n, "yz2: the buffer is too small"
    head = b"%x\t%x\n" % (n, len(body))
    # the stream starts at the next 32-byte place after the second number (Yz2DecodeSet)
    return head + bytes(((len(head) - 1 + 0x20) & ~0x1F) - len(head)) + out.raw[:n] + bytes(4)  # the reader looks ahead


def sections(das):
    """(entry offset, type, size, place) of the container's sections."""
    out = []
    for e in range(0x20, 0x400, 0x20):
        kind, size, _, at = struct.unpack_from(">4I", das, e)
        if not size:
            break
        out.append((e, kind, size, at))
    return out


def rebuild(das, body):
    s = sections(das)
    assert s and s[0][1] == 0 and s[0][3] == 0x400, "not a room container"
    parts = [(e, das[at:at + size]) for e, _, size, at in s]
    packed = pack(body)
    assert yz2.decode(packed)[0] == bytes(body), "yz2: the stream does not unpack to the same"
    # The section's size counts the text header (0x20) as on the discs; the reader reads whole 32-byte pieces.
    parts[0] = (parts[0][0], packed)
    out = bytearray(das[:0x400])
    for e, data in parts:
        struct.pack_into(">I", out, e + 4, len(data))
        struct.pack_into(">I", out, e + 12, len(out))
        out += data + bytes(-len(data) % 32)
    return bytes(out)


def archive(body):
    """The room archive's entries and tags."""
    n = struct.unpack_from(">I", body)[0]
    ofs = struct.unpack_from(">%dI" % n, body, 16)
    tags = [body[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i] for i in range(n)]
    ends = sorted(set(ofs)) + [len(body)]
    return [body[o:ends[ends.index(o) + 1]] if o else b"" for o in ofs], tags


def build_archive(body, entries):
    """The archive `body` with other entries (same count, same tags), each at a 32-byte place."""
    n = struct.unpack_from(">I", body)[0]
    old = struct.unpack_from(">%dI" % n, body, 16)
    out = bytearray(body[:min(o for o in old if o)])
    order = sorted((i for i in range(n) if old[i]), key=lambda i: old[i])
    for i in order:
        struct.pack_into(">I", out, 16 + 4 * i, len(out))
        out += entries[i] + bytes(-len(entries[i]) % 32)
    return bytes(out)
