"""Retarget three external calls in the pinned native RISC-V object.

The SDK bundles the verification handler and its key table functions in the
same translation unit. Global linker wrapping would also affect unrelated users.
"""

from pathlib import Path
import struct
import sys

image = bytearray(Path(sys.argv[1]).read_bytes())
assert image[:6] == b"\x7fELF\x01\x01"
shoff = struct.unpack_from("<I", image, 32)[0]
entsize, count, names_idx = struct.unpack_from("<HHH", image, 46)
sections = [struct.unpack_from("<10I", image, shoff + i * entsize) for i in range(count)]


def section(i):
    off, size = sections[i][4:6]
    return image[off : off + size]


def name(table, offset):
    return table[offset : table.index(0, offset)].decode()


def replace_section(i, data):
    image.extend(bytes(-len(image) % 4))
    struct.pack_into("<II", image, shoff + i * entsize + 16, len(image), len(data))
    image.extend(data)


calls = {
    ("ss_apsRequestKeyCmdHandle", "drv_generateRandomData"): "b91_request_link_key",
    ("ss_apsVerifyKeyCmdHandle", "ss_devKeyPairDelete"): "b91_prepare_verified_key",
    ("ss_apsVerifyKeyCmdHandle", "ss_devKeyPairSave"): "b91_store_verified_key",
}
symidx = next(i for i, sh in enumerate(sections) if sh[1] == 2)
stridx = sections[symidx][6]
symbols, strings = section(symidx), section(stridx)
for sh in sections:
    if sh[1] != 4 or sh[6] != symidx:  # SHT_RELA
        continue
    fn = name(section(names_idx), sections[sh[7]][0]).removeprefix(".text.")
    for rel in range(sh[4], sh[4] + sh[5], sh[9]):
        info = struct.unpack_from("<I", image, rel + 4)[0]
        if info & 255 != 18:  # R_RISCV_CALL
            continue
        old = name(strings, struct.unpack_from("<I", symbols, 16 * (info >> 8))[0])
        new = calls.pop((fn, old), None)
        if new is None:
            continue
        struct.pack_into("<I", image, rel + 4, ((len(symbols) // 16) << 8) | 18)
        symbols.extend(struct.pack("<IIIBBH", len(strings), 0, 0, 0x10, 0, 0))
        strings.extend(new.encode() + b"\0")
if calls:
    raise ValueError(f"SDK call sites missing: {list(calls)}")
replace_section(stridx, strings)
replace_section(symidx, symbols)
Path(sys.argv[1]).write_bytes(image)
