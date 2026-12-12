"""Update a B91 reference dongle running build 7 or later over its USB CDC port."""

import argparse
import asyncio
import struct
import zlib
from pathlib import Path

from bellows.ezsp import EZSP
import zigpy.config as conf

TARGET = b"B91-EZSP/BOARD_B91_DONGLE/APP-v1"


def validate(image):
    if not 80 <= len(image) <= 256 * 1024:
        raise ValueError("Invalid application size")
    if (image[6:8] != bytes([0x5D, 2]) or image[32:36] != b"KNLT"
            or int.from_bytes(image[24:28], "little") != len(image)):
        raise ValueError("Invalid B91 application header")
    if zlib.crc32(image[:-4]) ^ 0xFFFFFFFF != int.from_bytes(image[-4:], "little"):
        raise ValueError("Invalid Telink image CRC")
    return image.index(TARGET + bytes(1))


async def update(port, image):
    offset = validate(image)
    dev = EZSP(conf.SCHEMA_DEVICE({conf.CONF_DEVICE_PATH: port, conf.CONF_DEVICE_BAUDRATE: 115200}))

    async def request(op, data=b""):
        status, result = await dev.customFrame(b"B91" + bytes([op]) + data)
        if status:
            raise RuntimeError(f"USB update operation {op} failed with status {int(status):#x}")
        return bytes(result)

    await dev.connect()
    try:
        if await request(0) != TARGET:
            raise RuntimeError("Unexpected board identity")
        await request(1, struct.pack("<II", len(image), offset))
        for start in range(0, len(image), 128):
            await request(2, struct.pack("<I", start) + image[start:start + 128])
        await request(3)
        print("Image verified by the dongle. Restart requested.")
    finally:
        await dev.disconnect()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("image", type=Path)
    args = parser.parse_args()
    asyncio.run(update(args.port, args.image.read_bytes()))
