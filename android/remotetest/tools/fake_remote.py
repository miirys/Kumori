"""A pretend USB Bluetooth adapter with a pretend Siri Remote in range, for SimulatorTest.

Needs `pip install bumble` and ffmpeg. The adapter is served over TCP, so the app's Bluetooth
code talks to Google's Bumble stack instead of to itself.

    python3 tools/fake_remote.py 9100 [--legacy] [--no-address] [--realtek image.bin]
"""

import argparse
import asyncio
import struct
import subprocess

from bumble import hci
from bumble.controller import Controller
from bumble.core import AdvertisingData, UUID
from bumble.device import Device, DeviceConfiguration
from bumble.gatt import Characteristic, CharacteristicValue, Descriptor, Service
from bumble.host import Host
from bumble.link import LocalLink
from bumble.pairing import PairingConfig, PairingDelegate
from bumble.transport import open_transport


def opus_packets():
    """Four seconds of a rising tone as the remote would encode it: CELT, wideband, 20 ms."""
    ogg = subprocess.run(
        ["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "aevalsrc='0.4*sin(2*PI*(300+150*t)*t)':s=48000:d=4",
         "-c:a", "libopus", "-application", "lowdelay", "-frame_duration", "20", "-cutoff", "8000",
         "-b:a", "28k", "-vbr", "off", "-f", "ogg", "-"], check=True, capture_output=True).stdout
    packets, held, at = [], b"", 0
    while at < len(ogg):
        count = ogg[at + 26]
        lacing = ogg[at + 27:at + 27 + count]
        body = at + 27 + count
        for size in lacing:
            held += ogg[body:body + size]
            body += size
            if size < 255:
                packets.append(held)
                held = b""
        at = body
    return packets[2:]


class Air(LocalLink):
    """Bumble's link assumes both ends use a random address. A real adapter uses its own."""

    def send_acl_data(self, sender_controller, destination_address, transport, data):
        receiver = self.find_le_controller(destination_address)
        source = next(c.self_address for c in sender_controller.le_connections.values() if c.peer_address == destination_address)
        if receiver:
            asyncio.get_running_loop().call_soon(receiver.on_link_acl_data, source, transport, data)


class FakeAdapter(Controller):
    """Cuts what it receives into short packets, as adapters do. With an image, it also acts
    like a Realtek stick and checks that the firmware arrives whole."""

    def on_link_acl_data(self, sender_address, transport, data):
        handle = self.le_connections[sender_address].handle
        for at in range(0, len(data), 27):
            piece = data[at:at + 27]
            self.host.on_packet(struct.pack("<BHH", 2, handle | (0x1000 if at else 0x2000), len(piece)) + piece)

    def __init__(self, *args, image=None, **kwargs):
        super().__init__(*args, **kwargs)
        self.image, self.got = image, b""
        if image:
            self.manufacturer_company_identifier = 0x5D
            self.lmp_subversion, self.hci_revision = 0x8761, 0x0B

    def on_packet(self, packet):
        op = struct.unpack_from("<H", packet, 1)[0]
        if packet[0] == 1 and op in (0xFC6D, 0xFC20):
            reply = b"\0\1"
            if op == 0xFC20:
                self.got += packet[5:]
                if packet[4] & 0x80:
                    print("firmware", "ok" if self.got == self.image else "WRONG", len(self.got), flush=True)
                    self.lmp_subversion = 0xD922
                reply = b"\0" + packet[4:5]
            self.host.on_packet(bytes([4, 0x0E, 3 + len(reply), 1]) + packet[1:3] + reply)
            return
        super().on_packet(packet)


async def main():
    args = argparse.ArgumentParser()
    args.add_argument("port")
    args.add_argument("--legacy", action="store_true")
    args.add_argument("--no-address", action="store_true")
    args.add_argument("--realtek")
    args = args.parse_args()

    link = Air()
    transport = await open_transport(f"tcp-server:127.0.0.1:{args.port}")
    image = open(args.realtek, "rb").read() if args.realtek else None
    adapter = FakeAdapter("adapter", transport.source, transport.sink, link, "00:00:00:00:00:00" if args.no_address else "C0:11:22:33:44:55", image=image)
    adapter.le_features &= ~hci.LeFeatureMask.LE_EXTENDED_ADVERTISING

    config = DeviceConfiguration(name="", address=hci.Address("F0:12:34:56:78:9A"), le_privacy_enabled=True,
                                 irk=bytes(range(16)), le_rpa_timeout=900)
    remote = Device(config=config, host=Host())
    remote.host.controller = Controller("remote", link=link)
    remote.host.controller.host = remote.host
    remote.pairing_config_factory = lambda _: PairingConfig(
        sc=not args.legacy, mitm=False, bonding=True,
        delegate=PairingDelegate(PairingDelegate.IoCapability.NO_OUTPUT_NO_INPUT))

    # After the older pairing, the key in use is the one the remote handed out, found by its two
    # numbers (Core specification, volume 3, part H, 2.4.4). Bumble answers with the other side's.
    look_up = remote.get_long_term_key

    async def long_term_key(handle, rand, ediv):
        connection = remote.lookup_connection(handle)
        keys = await remote.keystore.get(str(connection.peer_address))
        ours = keys and keys.ltk_central
        if ours and (ours.rand, ours.ediv) == (rand, ediv):
            return ours.value
        return await look_up(handle, rand, ediv)

    remote.host.long_term_key_provider = long_term_key

    awake = asyncio.Event()
    secure = Characteristic.READ_REQUIRES_ENCRYPTION | Characteristic.WRITE_REQUIRES_ENCRYPTION

    def report(ident, kind):
        def written(_, value):
            if ident == 0x99 and value == b"\xaf":
                awake.set()
        notify = Characteristic.Properties.NOTIFY if kind == 1 else Characteristic.Properties.WRITE
        value = b"" if kind == 1 else CharacteristicValue(read=lambda _: b"\0", write=written)
        return Characteristic(UUID.from_16_bits(0x2A4D), Characteristic.Properties.READ | notify, secure, value,
                              [Descriptor(UUID.from_16_bits(0x2908), secure, bytes([ident, kind]))])

    buttons, sound, touch = report(0xFB, 1), report(0xFA, 1), report(0xFC, 1)
    remote.add_services([
        Service(UUID.from_16_bits(0x180A), [Characteristic(UUID.from_16_bits(0x2A24), Characteristic.Properties.READ, Characteristic.READABLE, b"A0000")]),
        # A service with a long UUID, as Apple's own ones have.
        Service(UUID("89D3502B-0F36-433A-8EF4-C502AD55F8DC"), [Characteristic(UUID("9B3C81D8-57B1-4A8A-B8DF-0E56F7CA51C2"), Characteristic.Properties.READ, Characteristic.READABLE, b"x")]),
        Service(UUID.from_16_bits(0x1812), [sound, report(0x98, 3), buttons, report(0x99, 3), touch, report(0xF0, 3)]),
    ])
    remote.gatt_server.max_mtu = 23
    await remote.power_on()
    packets = opus_packets()
    print("sound", hex(packets[5][0]), max(map(len, packets)), "bytes", flush=True)

    async def notify(connection, characteristic, value):
        # The real remote says 23 bytes and then sends whole frames anyway.
        connection.att_mtu = 517
        await remote.notify_subscriber(connection, characteristic, value, force=True)
        connection.att_mtu = 23

    async def talk(connection, frames, first, held):
        await notify(connection, buttons, b"\x20\0")
        for i, packet in enumerate(frames):
            if i == held:
                await notify(connection, buttons, b"\0\0")
            if i != 7:  # one packet lost on the way
                await notify(connection, sound, struct.pack("<HHB", 0, (first + i) & 0xFFFF, len(packet)) + packet.ljust(94, b"\0"))
            await asyncio.sleep(0.02)

    pairing_mode = AdvertisingData([
        (AdvertisingData.FLAGS, b"\x05"),
        (AdvertisingData.COMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS, b"\x12\x18"),
        (AdvertisingData.MANUFACTURER_SPECIFIC_DATA, bytes.fromhex("4c00070d021503029a78563412f04f5050")),
    ])
    for turn, data in enumerate([bytes(pairing_mode), b"\x02\x01\x04"]):
        awake.clear()
        arrived = asyncio.get_running_loop().create_future()
        remote.once("connection", arrived.set_result)
        await remote.start_advertising(advertising_data=data, scan_response_data=b"", auto_restart=False)
        connection = await arrived
        print("connected", turn, flush=True)
        await awake.wait()
        await asyncio.sleep(0.3)
        print("encrypted", bool(connection.encryption), flush=True)
        await notify(connection, buttons, b"\0\x02")
        await notify(connection, buttons, b"\0\0")
        # Held for two seconds, while the remote goes on sending past the release.
        # The counter wraps on the way.
        await talk(connection, packets[:150], 0xFFF0, 100)
        await asyncio.sleep(1)
        await connection.disconnect()
        await asyncio.sleep(0.2)
        # The address the remote shows changes all the time.
        await remote.update_rpa()
    await asyncio.sleep(1)
    print("done", flush=True)


asyncio.run(main())
