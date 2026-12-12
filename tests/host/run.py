"""Run both stock host drivers against the same native firmware implementation."""

import argparse
from contextlib import contextmanager
import ctypes
import json
import os
from pathlib import Path
import secrets
import shlex
import subprocess
import sys
import tempfile
import struct
import time

from zigpy.util import aes_mmo_hash

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def build_model(build, work):
    entries = json.loads((build / "compile_commands.json").read_text())
    radio = next(e for e in entries if Path(e["file"]) == ROOT / "firmware/radio.c")
    flags = [f for f in shlex.split(radio["command"]) if f.startswith(("-D", "-I"))]
    board_test = work / "board-test"
    subprocess.run(
        [
            "cc", "-w", "-fno-builtin", *flags, "-UNDEBUG", "-I", HERE / "mock",
            HERE / "board.c", ROOT / "firmware/app_ui.c", ROOT / "firmware/usb_serial.c",
            "-o", board_test,
        ],
        check=True,
    )
    subprocess.run([board_test], check=True)
    print("Reference-board GPIO gestures, indicator timing and USB descriptors passed", flush=True)
    af = next(e["file"] for e in entries if e["file"].endswith("/zigbee/af/zb_af.c"))
    subprocess.run(
        [
            "cc",
            "-shared",
            "-fPIC",
            "-w",
            "-fno-builtin",
            "-ffunction-sections",
            "-fdata-sections",
            f"-Wl,--gc-sections,--version-script={HERE / 'exports'},-z,defs",
            *flags,
            "-I",
            HERE / "mock",
            HERE / "model.c",
            HERE / "model-mmo.c",
            HERE / "unused.c",
            HERE / "model-platform.c",
            *(
                ROOT / "firmware" / f
                for f in ("ash.c", "ezsp.c", "interpan.c", "gp_host.c", "security.c", "peers.c", "sampleGatewayEpCfg.c")
            ),
            af,
            "-Wl,--allow-multiple-definition",
            "-lcrypto",
            "-o",
            work / "model.so",
        ],
        check=True,
    )


def check_security(work):
    lib = ctypes.CDLL(str(work / "model.so"))
    lib.sim_init()
    root, key, ieee = secrets.token_bytes(16), secrets.token_bytes(16), secrets.token_bytes(8)
    inner = aes_mmo_hash(bytes(x ^ 0x36 for x in root) + ieee)
    expected = aes_mmo_hash(bytes(x ^ 0x5C for x in root) + bytes(inner))
    initial = bytes.fromhex("840b") + root + key + bytes([7]) + bytes(8) + ieee
    status = lib.sim_security(initial, bytes(expected))
    if status:
        raise AssertionError(f"Security test failed at step {status}")
    print(
        "Fresh formation and build-2 NV restore select active-key transport and preserve security state",
        flush=True,
    )
    print(
        "Device key derivation, replay counter, token reload and transient expiry passed",
        flush=True,
    )


def check_update(work, binary):
    lib = ctypes.CDLL(str(work / "model.so"))
    image = binary.read_bytes()
    tag = image.index(b"B91-EZSP/BOARD_B91_DONGLE/APP-v1" + bytes(1))
    result = ctypes.create_string_buffer(220)
    def command(op, data=b""):
        payload = b"B91" + bytes([op]) + data
        frame = bytes([len(payload)]) + payload
        assert lib.updateCommand(frame, len(frame), result) >= 2
        return result.raw[0]

    def begin(offset=tag):
        return command(1, struct.pack("<II", len(image), offset))

    def append(pos, data):
        return command(2, struct.pack("<I", pos) + data)

    def transfer(data):
        for pos in range(0, len(data), 128):
            assert append(pos, data[pos:pos + 128]) == 0

    lib.sim_flash_init()
    assert lib.sim_markers() == 1
    assert command(1, struct.pack("<II", 262145, tag)) != 0
    assert begin() == 0 and append(0, image[:128]) == 0
    assert append(0, image[:128]) != 0 and command(3) != 0
    lib.updateDisconnect()
    assert append(128, image[128:256]) != 0 and lib.sim_markers() == 1
    damaged = bytearray(image)
    damaged[-1] ^= 1
    assert begin() == 0
    transfer(bytes(damaged))
    assert command(3) != 0 and lib.sim_markers() == 1
    assert begin(tag + 1) == 0
    transfer(image)
    assert command(3) != 0 and lib.sim_markers() == 1
    for markers in (2, 1):
        assert begin() == 0
        transfer(image)
        assert command(3) == 0 and lib.sim_markers() == markers
        lib.sim_update_restart()
    assert begin() == 0
    lib.sim_flash_fail(0x40000)
    assert append(0, image[:128]) != 0 and lib.sim_markers() == 1
    lib.sim_update_restart()
    assert begin() == 0
    transfer(image)
    lib.sim_flash_fail(32)
    assert command(3) != 0 and lib.sim_markers() == 3
    lib.sim_update_restart()
    assert begin() != 0 and lib.sim_markers() == 3
    print("USB update validated both slots, interrupted writes, CRC, board tag and marker failures", flush=True)


@contextmanager
def coordinator(work, label):
    port_file = work / label
    port_file.unlink(missing_ok=True)
    radio = subprocess.Popen([sys.executable, HERE / "serial-model.py", port_file], cwd=work,
                             env={**os.environ, "TEST_TARGET": "1" if label == "target" else ""})
    try:
        for _ in range(100):
            if port_file.exists() and port_file.stat().st_size:
                break
            if radio.poll() is not None:
                raise RuntimeError("Radio model terminated before opening the port")
            time.sleep(0.05)
        else:
            raise TimeoutError("Radio model did not open a port")
        yield port_file.read_text(), radio.pid
    finally:
        radio.terminate()
        radio.wait(timeout=5)


def run_driver(work, driver, use_target=False):
    with coordinator(work, "source") as (port, pid):
        env = dict(os.environ, TEST_PORT=port, TEST_RADIO_PID=str(pid), B91_TEST_WORK=str(work))
        if use_target:
            with coordinator(work, "target") as (target, target_pid):
                env.update(TEST_TARGET_PORT=target, TEST_TARGET_PID=str(target_pid))
                subprocess.run(driver, env=env, check=True, timeout=240)
        else:
            subprocess.run(driver, env=env, check=True, timeout=180)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        build_model(args.build, work)
        check_security(work)
        # Reuse the formed coordinator from the security fixture in this process.
        maintenance = ctypes.CDLL(str(work / "model.so"))
        maintenance.sim_maintenance()
        print("Key rotation, removal, tables, GP control, Touchlink scan, APS size and stalled confirmations passed", flush=True)
        binary = (args.build / "b91-ezsp.bin").resolve()
        check_update(work, binary)
        with coordinator(work, "usb") as (port, _):
            subprocess.run([sys.executable, ROOT / "tools/usb-update.py", port, binary],
                           check=True, timeout=120)
        run_driver(work, ["node", HERE / "integration.cjs"])
        run_driver(work, [sys.executable, HERE / "integration.py"], use_target=True)
