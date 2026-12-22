"""Run the stock bellows driver against the firmware serial model."""

import asyncio
import os
import signal
import struct
from pathlib import Path

from zigpy.ota import OtaImageWithMetadata
from zigpy.ota.image import OTAImage
from zigpy.ota.manager import update_firmware
from zigpy.ota.providers import BaseOtaImageMetadata
from dataclasses import replace

import zigpy.types as t
from bellows.zigbee.application import ControllerApplication
from zigpy.endpoint import Status
from zigpy.exceptions import NetworkNotFormed
from zigpy.zdo.types import SimpleDescriptor


async def check_switch_endpoints(app, dev):
    """Extend the interview fixture with four switch servers and check both EZSP callbacks."""
    sent = []
    received = []

    def record_frame(name, args):
        if name in ("messageSentHandler", "incomingMessageHandler"):
            frame = args[2] if name == "messageSentHandler" else args[1]
            if frame.clusterId == 0x0007:
                target = sent if name == "messageSentHandler" else received
                target.append((frame.sourceEndpoint, frame.destinationEndpoint))

    callback = app._ezsp.add_callback(record_frame)
    try:
        actions = {1: 1, 2: 2, 3: 1, 4: 2}
        for number, action in actions.items():
            endpoint = dev.endpoints.get(number) or dev.add_endpoint(number)
            endpoint.profile_id = 0x0104
            switch = endpoint.add_input_cluster(0x0007)
            endpoint.status = Status.ZDO_INIT
            result = await switch.write_attributes({"switch_actions": action})
            assert result[0][0].status == 0
        for number, action in actions.items():
            switch = dev.endpoints[number].in_clusters[0x0007]
            values, errors = await switch.read_attributes(["switch_actions"], allow_cache=False)
            assert not errors and values["switch_actions"] == action
        assert sent == [(number, number) for number in actions] * 2
        assert received == [(number, 1) for number in actions] * 2
        await app.add_endpoint(
            SimpleDescriptor(
                endpoint=4,
                profile=0x0104,
                device_type=0,
                device_version=0,
                input_clusters=[],
                output_clusters=[0x0007],
            )
        )
        switch = dev.endpoints[4].in_clusters[0x0007]
        values, errors = await switch.read_attributes(["switch_actions"], allow_cache=False)
        assert not errors and values["switch_actions"] == actions[4]
        assert sent[-1] == received[-1] == (4, 4)
        values, errors = await dev.endpoints[2].in_clusters[0x0007].read_attributes(
            ["switch_actions"], allow_cache=False
        )
        assert not errors and values["switch_actions"] == actions[2]
        assert sent[-1] == (2, 2) and received[-1] == (2, 1)
        print("bellows EP1-4 switch writes, readback and APS callbacks passed", flush=True)
    finally:
        app._ezsp.remove_callback(callback)


async def check_ota(dev):
    payload = bytes(range(256)) * 3
    element = struct.pack("<HI", 0, len(payload)) + payload
    binary = struct.pack("<IHHHHHIH32sI", 0x0BEEF11E, 0x100, 56, 0, 0x1234, 1, 2,
                         2, b"B91 simulated end device", 56 + len(element)) + element
    firmware, tail = OTAImage.deserialize(binary)
    assert not tail
    image = OtaImageWithMetadata(firmware=firmware, metadata=BaseOtaImageMetadata(
        manufacturer_id=0x1234, image_type=1, file_version=2))
    dev.ota_in_progress = True
    try:
        assert await asyncio.wait_for(update_firmware(dev, image), timeout=30) == 0
    finally:
        dev.ota_in_progress = False
    capture = Path(os.environ["B91_TEST_WORK"]) / "source.ota"
    for _ in range(40):
        if capture.exists():
            break
        await asyncio.sleep(0.05)
    assert capture.read_bytes() == binary
    print(f"zigpy OTA client verified all {len(binary)} bytes and Upgrade End", flush=True)


async def check_migration(app, cfg):
    backup = await app.backups.create_backup(load_devices=True)
    peer = app.get_device(nwk=0xabcd).ieee
    source_keys = {k.partner_ieee: k.key for k in backup.network_info.key_table}
    assert peer in source_keys
    assert peer in backup.network_info.children
    assert backup.network_info.nwk_addresses[peer] == 0xabcd
    target = ControllerApplication({**cfg, "device": {**cfg["device"], "path": os.environ["TEST_TARGET_PORT"]}})
    await target.connect()
    try:
        assert (await target._ezsp.getEui64())[0] != backup.node_info.ieee
        await target.backups.restore_backup(backup)
        for reboot in (False, True):
            if reboot:
                await target.disconnect()
                os.kill(int(os.environ["TEST_TARGET_PID"]), signal.SIGUSR1)
                await asyncio.sleep(0.1)
                await target.connect()
                await target.start_network()
            await target.load_network_info(load_devices=True)
            net = target.state.network_info
            assert target.state.node_info.ieee == backup.node_info.ieee
            assert net.pan_id == backup.network_info.pan_id and net.extended_pan_id == backup.network_info.extended_pan_id
            assert net.network_key.key == backup.network_info.network_key.key
            assert net.network_key.tx_counter >= backup.network_info.network_key.tx_counter + 10000
            assert {k.partner_ieee: k.key for k in net.key_table} == source_keys
            assert peer in net.children and net.nwk_addresses[peer] == 0xabcd
    finally:
        await target.disconnect()
    print("Independent coordinator backup restored child, PAN, keys, counters after target restart", flush=True)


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
        assert await ncp.get_board_info() == ("TELINK", "B91-EZSP", "0.2.0.0 build 8")
        assert not await ncp.can_burn_userdata_custom_eui64()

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
        assert app.state.node_info.model == "B91-EZSP"
        assert app.state.node_info.manufacturer == "TELINK"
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
        await asyncio.wait_for(check_switch_endpoints(app, dev), timeout=10)
        await check_ota(dev)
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
        await check_migration(app, cfg)
        await check_address_restore(app)
    finally:
        await app.disconnect()


asyncio.run(main())
