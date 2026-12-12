"""Exercise firmware ASH framing, retransmission and reset against bellows frame types."""

import ctypes
import subprocess
import tempfile
from pathlib import Path
from bellows.ash import (
    AckFrame,
    AshProtocol,
    DataFrame,
    ErrorFrame,
    NakFrame,
    RstFrame,
    RStackFrame,
    parse_frame,
)

firmware = Path(__file__).resolve().parents[1] / "firmware"
build = tempfile.TemporaryDirectory()
stub = Path(build.name) / "radio_stub.c"
stub.write_text(
    '#include "ezsp.h"\n'
    "void radio_session_reset(void) {}\n"
    "int radio_command(uint16_t id, const uint8_t *p, unsigned n, uint8_t *out) { return RADIO_UNKNOWN; }\n"
)
library = Path(build.name) / "ash-test.so"
subprocess.run(
    [
        "cc",
        "-std=c99",
        "-shared",
        "-fPIC",
        "-I",
        str(firmware),
        str(firmware / "ash.c"),
        str(firmware / "ezsp.c"),
        str(stub),
        "-o",
        str(library),
    ],
    check=True,
)
lib = ctypes.CDLL(str(library))


def receive(raw):
    for b in raw:
        lib.ash_receive(bytes([b]), 1)


def send(frame):
    receive(AshProtocol._stuff_bytes(frame.to_bytes()) + b"\x7e")


def drain():
    buf = ctypes.create_string_buffer(2048)
    n = lib.ash_read_tx(buf, len(buf))
    blob = buf.raw[:n].lstrip(b"\x1a")
    return [parse_frame(AshProtocol._unstuff_bytes(p)) for p in blob.split(b"\x7e") if p]


send(RstFrame())
assert isinstance(drain()[0], RStackFrame)
cmd = DataFrame(frm_num=0, re_tx=False, ack_num=0, ezsp_frame=bytes([0, 0, 0, 13]))
send(cmd)
ack, response = drain()
assert isinstance(ack, AckFrame) and ack.ack_num == 1 and response.frm_num == 0
send(cmd.replace(re_tx=True))
assert len(drain()) == 1  # duplicate is acknowledged without rerunning VERSION
send(NakFrame(res=0, ncp_ready=False, ack_num=0))
(retry,) = drain()
assert retry.re_tx and response.ezsp_frame == retry.ezsp_frame
send(AckFrame(res=0, ncp_ready=False, ack_num=1))
bad = bytearray(cmd.replace(frm_num=1, ack_num=1).to_bytes())
bad[-1] ^= 0x80
receive(AshProtocol._stuff_bytes(bad) + b"\x7e")
(nak,) = drain()
assert isinstance(nak, NakFrame) and nak.ack_num == 1
send(DataFrame(frm_num=1, re_tx=False, ack_num=1, ezsp_frame=bytes([1, 0, 1, 5, 0])))
ack, response = drain()
for tick in range(1, 6):
    lib.ash_poll(tick * 1600)
    (r,) = drain()
    assert r.re_tx and r.ezsp_frame == response.ezsp_frame
lib.ash_poll(9600)
(err,) = drain()
assert isinstance(err, ErrorFrame)
send(RstFrame())
assert isinstance(drain()[0], RStackFrame)
assert not lib.ezspSessionActive()
lib.ezsp_callback.restype = ctypes.c_bool
send(cmd)
drain()
send(AckFrame(res=0, ncp_ready=False, ack_num=1))
assert not drain()
for index in range(20):
    assert lib.ezsp_callback(0x45, bytes([index]), 1)
(first,) = drain()
assert first.ezsp_frame == bytes([0, 0x90, 1, 0x45, 0, 0])
assert not lib.ezsp_callback(0x45, b"x", 1)
lib.ezspCallbackLost()
# The host leaves the first report unacknowledged while submitting a command.
send(DataFrame(frm_num=1, re_tx=False, ack_num=1, ezsp_frame=bytes([1, 0, 1, 5, 0])))
(ack,) = drain()
assert isinstance(ack, AckFrame) and ack.ack_num == 2
send(NakFrame(res=0, ncp_ready=False, ack_num=1))
(retry,) = drain()
assert retry.re_tx and retry.ezsp_frame == first.ezsp_frame
send(AckFrame(res=0, ncp_ready=False, ack_num=2))
(reply,) = drain()
assert reply.ezsp_frame == bytes([1, 0x81, 1, 5, 0])  # one-shot EZSP overflow flag
last = reply
for index in range(1, 20):
    send(AckFrame(res=0, ncp_ready=False, ack_num=(last.frm_num + 1) % 8))
    (last,) = drain()
    assert last.ezsp_frame == bytes([0, 0x90, 1, 0x45, 0, index])
send(AckFrame(res=0, ncp_ready=False, ack_num=(last.frm_num + 1) % 8))
assert not drain()
assert lib.ezsp_callback(0x45, b"y", 1)
send(RstFrame())
(reset,) = drain()
assert isinstance(reset, RStackFrame) and not lib.ezspSessionActive()
assert not lib.ezsp_callback(0x45, b"z", 1)
send(cmd)
_, reply = drain()
assert reply.ezsp_frame[1] == 0x80
print("20 queued callbacks, priority response, retransmission, FIFO, overflow and session isolation passed")
print("ASH v2 CRC/NAK, duplicate suppression, retransmission, timeout and reset passed")

# One virtual day of full callback bursts, including 32-bit millisecond rollover.
send(AckFrame(res=0, ncp_ready=False, ack_num=(reply.frm_num + 1) % 8))
assert not drain()
for burst in range(2880):
    lib.ash_poll((0xFFFF0000 + burst * 30000) & 0xFFFFFFFF)
    for index in range(20):
        item = (burst * 20 + index).to_bytes(4, "little")
        assert lib.ezsp_callback(0x45, item, len(item))
    for index in range(20):
        (frame,) = drain()
        assert frame.ezsp_frame[5:] == (burst * 20 + index).to_bytes(4, "little")
        send(AckFrame(res=0, ncp_ready=False, ack_num=(frame.frm_num + 1) % 8))
    assert not drain()
print("57,600 ASH callbacks delivered in order over 24 simulated hours including timer rollover")
