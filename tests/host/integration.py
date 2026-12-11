"""Run the stock bellows driver against the firmware serial model."""

import asyncio
import os
import signal
from dataclasses import replace

import zigpy.types as t
from bellows.zigbee.application import ControllerApplication
from zigpy.exceptions import NetworkNotFormed


async def check_address_restore(app):
    (factory,) = await app._ezsp.getEui64()
    backup = await app.backups.create_backup(load_devices=False)

    # Exercise the same preflight and restore entry points as ZHA radio migration.
    for ieee in (
        t.EUI64.convert("02:00:00:00:00:00:ca:01"),
        t.EUI64.convert("02:00:00:00:00:00:ca:02"),
    ):
        restored = replace(
            backup,
            node_info=backup.node_info.replace(ieee=ieee),
            network_info=backup.network_info.replace(
                tc_link_key=backup.network_info.tc_link_key.replace(partner_ieee=ieee)
            ),
        )
        assert await app.can_write_network_settings(
            network_info=restored.network_info, node_info=restored.node_info
        )
        await app.backups.restore_backup(restored)
        assert app.state.node_info.ieee == ieee
        assert app.state.network_info.tc_link_key.partner_ieee == ieee
        assert app.state.network_info.pan_id == backup.network_info.pan_id
        assert app.state.network_info.network_key.key == backup.network_info.network_key.key
        assert (
            app.state.network_info.network_key.tx_counter
            >= backup.network_info.network_key.tx_counter + 10000
        )
        backup = await app.backups.create_backup(load_devices=False)

    await app.disconnect()
    os.kill(int(os.environ["TEST_RADIO_PID"]), signal.SIGUSR1)
    await asyncio.sleep(0.1)
    await app.connect()
    await app.start_network()
    assert (await app._ezsp.getEui64())[0] == ieee
    token_id = 0xE12A
    token = await app._ezsp.getTokenData(token=token_id, index=0)
    assert token.status == 0 and bytes(token.value) == ieee.serialize()
    for index, data in ((1, factory.serialize()), (0, b"short"), (0, factory.serialize())):
        (status,) = await app._ezsp.setTokenData(token=token_id, index=index, token_data=data)
        assert status != 0
    assert (await app._ezsp.getEui64())[0] == ieee
    await app._ezsp.leaveNetwork()
    await app.disconnect()
    os.kill(int(os.environ["TEST_RADIO_PID"]), signal.SIGUSR1)
    await asyncio.sleep(0.1)
    await app.connect()
    assert (await app._ezsp.getEui64())[0] == ieee
    await app._ezsp.reset_custom_eui64()
    assert (await app._ezsp.getEui64())[0] == factory
    await app._ezsp.write_custom_eui64(ieee)
    assert (await app._ezsp.getEui64())[0] == ieee
    await app.reset_network_info()
    assert (await app._ezsp.getEui64())[0] == factory
    assert bytes((await app._ezsp.getTokenData(token=token_id, index=0)).value) == b"\xff" * 8
    print(
        "bellows restored two coordinator identities, power-cycled and recovered the factory IEEE",
        flush=True,
    )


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
        await check_address_restore(app)
    finally:
        await app.disconnect()


asyncio.run(main())
