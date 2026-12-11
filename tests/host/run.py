"""Run both stock host drivers against the same native firmware implementation."""

import argparse
import ctypes
import json
import os
from pathlib import Path
import secrets
import shlex
import subprocess
import sys
import tempfile
import time

from zigpy.util import aes_mmo_hash

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def build_model(build, work):
    entries = json.loads((build / "compile_commands.json").read_text())
    radio = next(e for e in entries if Path(e["file"]) == ROOT / "firmware/radio.c")
    flags = [f for f in shlex.split(radio["command"]) if f.startswith(("-D", "-I"))]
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
            *(ROOT / "firmware" / f for f in ("ash.c", "ezsp.c", "security.c", "peers.c")),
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


def run_driver(work, driver):
    port_file = work / "port"
    port_file.unlink(missing_ok=True)
    radio = subprocess.Popen([sys.executable, HERE / "serial-model.py", port_file], cwd=work)
    try:
        for _ in range(100):
            if port_file.exists() and port_file.stat().st_size:
                break
            if radio.poll() is not None:
                raise RuntimeError("Radio model terminated before opening the port")
            time.sleep(0.05)
        else:
            raise TimeoutError("Radio model did not open a port")
        env = dict(
            os.environ,
            TEST_PORT=port_file.read_text(),
            TEST_RADIO_PID=str(radio.pid),
            B91_TEST_WORK=str(work),
        )
        subprocess.run(driver, env=env, check=True, timeout=180)
    finally:
        radio.terminate()
        radio.wait(timeout=5)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        build_model(args.build, work)
        check_security(work)
        run_driver(work, ["node", HERE / "integration.cjs"])
        run_driver(work, [sys.executable, HERE / "integration.py"])
