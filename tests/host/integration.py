"""Run the stock bellows driver against the firmware serial model."""

import asyncio
import os
import signal
from bellows.zigbee.application import ControllerApplication
from zigpy.exceptions import NetworkNotFormed


async def main():
    cfg = {
        "device": {"path": os.environ["TEST_PORT"], "baudrate": 115200},
        "use_thread": False,
        "database_path": None,
    }
    app = ControllerApplication(cfg)
    await app.connect()
    try:
        ncp = app._ezsp
        assert ncp.ezsp_version == 13

        async def boot_counter():
            result = await app._ezsp.getTokenData(token=0x1E263, index=0)
            assert result.status == 0
            return int.from_bytes(result.value, "little")

        assert await boot_counter() == 1
        await ncp.tokenFactoryReset(excludeOutgoingFC=True, excludeBootCounter=True)
        assert await boot_counter() == 1
        await ncp.tokenFactoryReset(excludeOutgoingFC=False, excludeBootCounter=False)
        assert await boot_counter() == 0
        for n in range(16):
            payload = bytes(((x + n) & 255 for x in range(100)))
            assert bytes((await ncp.echo(payload))[0]) == payload
        assert app._created_device_endpoints
        print(
            "bellows ControllerApplication.connect: EZSP v13, 16 ECHOs, endpoints",
            [d.endpoint for d in app._created_device_endpoints],
            flush=True,
        )
        try:
            await app.start_network()
        except NetworkNotFormed:
            print("start_network correctly reports factory-new radio", flush=True)
        else:
            raise AssertionError("New radio unexpectedly resumed a network")
        await app.form_network()
        await app.start_network()
        await app.load_network_info(load_devices=True)
        assert app.state.network_info.channel in range(11, 27)
        assert app.state.network_info.stack_specific["ezsp"]["hashed_tclk"]
        packets = []
        receive = app.packet_received

        def record(packet):
            if packet.cluster_id == 6:
                packets.append(bytes(packet.data.serialize()))
            receive(packet)

        app.packet_received = record
        await app.permit(37)
        await asyncio.sleep(4)
        dev = app.get_device(nwk=0xABCD)
        print("remote interview", dev.is_initialized, dev.model, flush=True)
        assert dev.is_initialized and dev.model == "SNZB-01P"
        assert bytes([1, 42, 2]) in packets
        print("received Toggle", flush=True)
        await app.permit(0)
        pan = app.state.network_info.pan_id
        key = app.state.network_info.network_key.key
        previous_boots = await boot_counter()
        await app.disconnect()
        os.kill(int(os.environ["TEST_RADIO_PID"]), signal.SIGUSR1)
        await asyncio.sleep(0.1)
        await app.connect()
        assert await boot_counter() == previous_boots + 1
        await app.start_network()
        await app.load_network_info(load_devices=True)
        assert (
            pan == app.state.network_info.pan_id and key == app.state.network_info.network_key.key
        )
        print("bellows formed, scanned, resumed and read coordinator backup", flush=True)
    finally:
        await app.disconnect()


asyncio.run(main())
