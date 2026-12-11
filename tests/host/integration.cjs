const assert = require('node:assert/strict');
const path = require('node:path');
const {randomBytes} = require('node:crypto');
const {setTimeout: delay} = require('node:timers/promises');
const dist = path.dirname(require.resolve('zigbee-herdsman'));
const {Ezsp} = require(path.join(dist, 'adapter/ember/ezsp/ezsp.js'));
const {AdapterTransport} = require(path.join(dist, 'adapter/transport.js'));
const {Controller, setLogger} = require('zigbee-herdsman');
setLogger({debug() {}, info() {}, warning() {}, error() {}});
const transport = {
    path: process.env.TEST_PORT,
    adapter: 'ember',
    rtscts: false,
    baudRate: 115200
};
(async () => {
    const ezsp = new Ezsp(new AdapterTransport(transport));
    try {
        assert.equal(await ezsp.start(), 0);
        assert.equal((await ezsp.ezspVersion(19))[0], 13);
        assert.equal((await ezsp.ezspVersion(13))[0], 13);
        ezsp.setProtocolVersion(13);
        const [versionStatus, version] = await ezsp.ezspGetVersionStruct();
        assert.equal(versionStatus, 0);
        assert.equal(version.build, 3);
        for (let i = 0; i < 12; i++) {
            const data = Array.from({length: 90}, (_, j) => (i * 11 + j) & 255);
            assert.deepEqual(Array.from(await ezsp.ezspEcho(Buffer.from(data))), data);
        }
        assert.equal(await ezsp.ezspNetworkState(), 0);
        assert.equal(await ezsp.ezspAddEndpoint(1, 0x104, 0x65, 1, [0, 3, 6], [6]), 0);
        assert.equal((await ezsp.ezspGetEndpointFlags(1))[0], 0);
        console.log(
            'Ember ASH reset, two VERSION requests, 12 ECHOs, networkState, endpoint registration passed');
    } finally {
        await ezsp.stop();
    }
    const dir = process.env.B91_TEST_WORK;
    const options = {
        network: {
            panID: 0x4321,
            extendedPanID: [1, 2, 3, 4, 5, 6, 7, 8],
            networkKey: [...randomBytes(16)],
            channelList: [15],
            networkKeyDistribute: false
        },
        transport,
        databasePath: path.join(dir, 'test.db'),
        backupPath: path.join(dir, 'backup.json'),
        adapter: {disableLED: false},
        acceptJoiningDeviceHandler: async () => true
    };
    for (const expected of ['reset', 'resumed']) {
        if (expected === 'resumed') {
            process.kill(Number(process.env.TEST_RADIO_PID), 'SIGUSR1');
            await delay(100);
        }
        const controller = new Controller(options);
        const result = await controller.start();
        assert.equal(result, expected);
        const params = await controller.adapter.getNetworkParameters();
        assert.equal(params.panID, 0x4321);
        assert.equal(params.channel, 15);
        const backup = await controller.adapter.backup([]);
        assert.deepEqual(backup.networkOptions.networkKey, Buffer.from(options.network.networkKey));
        assert.ok(backup.ezsp.hashed_tclk.length === 16);
        const endpoints = controller.getDevices().find(d => d.type === 'Coordinator').endpoints;
        assert.ok(endpoints.length > 0);
        if (expected === 'reset') {
            const buttons = [];
            controller.adapter.on('zclPayload', p => {
                if (p.clusterID === 6)
                    buttons.push(p.data[2]);
            });
            await controller.permitJoin(37);
            for (let i = 0;
                 i < 120 && controller.getDeviceByNetworkAddress(0xabcd)?.interviewState !== 'SUCCESSFUL';
                 ++i)
                await delay(200);
            const dev = controller.getDeviceByNetworkAddress(0xabcd);
            assert(dev, 'device join');
            console.log(
                'herdsman Controller.start, coordinator interview, permit, Model:', dev.modelID,
                'interview:', dev.interviewState);
            assert.equal(dev.modelID, 'SNZB-01P');
            assert.equal(dev.interviewState, 'SUCCESSFUL');
            assert(buttons.includes(2));
            console.log('received Toggle');
            await controller.permitJoin(0);
        }
        await controller.stop();
        console.log('ember', expected, 'endpoints', endpoints.map(e => e.ID), 'backup verified');
    }
})().catch(e => {
    console.error(e.message);
    process.exit(1);
});
