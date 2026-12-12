"""Connect the native coordinator model to a pseudo-terminal for a stock host driver."""

import ctypes
import os
import pty
import select
import signal
import sys
import time
import tty
from pathlib import Path

lib = ctypes.CDLL("./model.so")
if os.environ.get("TEST_TARGET"):
    lib.sim_factory(2)
lib.sim_init()
lib.sim_flash_init()


def power_cycle(*_):
    if not lib.sim_power_cycle():
        raise RuntimeError("Could not restore SDK model tokens")


signal.signal(signal.SIGUSR1, power_cycle)
master, slave = pty.openpty()
tty.setraw(slave)
Path(sys.argv[1]).write_text(os.ttyname(slave))
while True:
    if select.select([master], [], [], 0.01)[0]:
        data = os.read(master, 1024)
        for i in range(0, len(data), 3):
            seg = data[i : i + 3]
            lib.ash_receive(seg, len(seg))
    lib.sim_step(int(time.monotonic() * 1000) & 0xFFFFFFFF)
    capture = ctypes.create_string_buffer(4096)
    received = lib.sim_ota_received(capture, len(capture))
    if received:
        Path(sys.argv[1]).with_suffix(".ota").write_bytes(capture.raw[:received])
    buf = ctypes.create_string_buffer(1024)
    n = lib.ash_read_tx(buf, len(buf))
    if n:
        os.write(master, buf.raw[:n])
