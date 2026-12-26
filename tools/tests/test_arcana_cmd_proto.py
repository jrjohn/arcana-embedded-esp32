"""Host tests for the command channel clients: known answers shared with the firmware tests,
both directions, version mismatch. `python3 tools/tests/test_arcana_cmd_proto.py --write`
regenerates Tests/vectors/command_v2.txt."""

import asyncio
import os
import sys
import types
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools"))

import arcana_cmd_proto as p      # noqa: E402
import ble_crypto_test            # noqa: E402
import mqtt_crypto_test           # noqa: E402
from cryptography.hazmat.primitives.asymmetric import ec  # noqa: E402

VECTORS = os.path.join(ROOT, "Tests", "vectors", "command_v2.txt")
KEY = bytes(range(32))


def private(first):
    return ec.derive_private_key(int.from_bytes(bytes(range(first, first + 32)), "big"), ec.SECP256R1())


def public(key):
    n = key.public_key().public_numbers()
    return n.x.to_bytes(32, "big") + n.y.to_bytes(32, "big")


class Device:
    """What the firmware does, for one client."""

    def __init__(self, key, private_key=None, salt=None):
        self.key, self.private, self.salt = key, private_key or ec.generate_private_key(ec.SECP256R1()), salt
        self.rx = self.tx = None

    def answer(self, frame):
        payload, flags, _ = p.frame_decode(frame)
        if flags & p.FLAG_HANDSHAKE:
            return self.key_exchange(payload)
        msg = self.rx.open(payload)
        cluster_command = msg.replace(b"\x08", b"").replace(b"\x10", b"")
        assert cluster_command == b"\x01", msg.hex()              # the tests only send ping
        return p.frame_encode(self.tx.seal(b"\x10\x01\x22\x08" + bytes(range(1, 9))))

    def key_exchange(self, payload):
        channel = p.CcmChannel(p.hkdf(self.key, payload[:16], p.INFO_HANDSHAKE["c2d"]))
        client_pub = channel.open(payload[16:])[-64:]
        mine = public(self.private)
        peer = ec.EllipticCurvePublicNumbers(int.from_bytes(client_pub[:32], "big"),
                                             int.from_bytes(client_pub[32:], "big"),
                                             ec.SECP256R1()).public_key()
        shared = self.private.exchange(ec.ECDH(), peer)
        self.rx = p.CcmChannel(p.hkdf(shared, self.key, p.INFO_SESSION["c2d"]))
        self.tx = p.CcmChannel(p.hkdf(shared, self.key, p.INFO_SESSION["d2c"]))
        tag = p.hmac.new(self.key, mine + client_pub, "sha256").digest()
        salt = self.salt or os.urandom(16)
        channel = p.CcmChannel(p.hkdf(self.key, salt, p.INFO_HANDSHAKE["d2c"]))
        return p.frame_encode(salt + channel.seal(b"\x08\x04\x10\x01\x22\x60" + mine + tag),
                              p.FLAG_FIN | p.FLAG_HANDSHAKE)


def build_vectors():
    client_salt, device_salt = bytes(range(0xA0, 0xB0)), bytes(range(0xC0, 0xD0))
    client, device = p.CommandClient(KEY, private(0x21)), Device(KEY, private(0x41), device_salt)
    v = {"command_key": KEY, "client_private": bytes(range(0x21, 0x41)),
         "device_private": bytes(range(0x41, 0x61)), "client_salt": client_salt,
         "device_salt": device_salt}
    v["kex_request_frame"] = client.key_exchange_request(client_salt)
    v["kex_response_frame"] = device.answer(v["kex_request_frame"])
    client.accept_key_exchange(v["kex_response_frame"])
    v["ping_frame"] = client.command(*p.COMMANDS["ping"])
    v["ping_response_payload"] = bytes(range(1, 9))
    v["ping_response_frame"] = device.answer(v["ping_frame"])
    v["version_notice_frame"] = p.frame_encode(b"\x02", sid=p.SID_VERSION_NOTICE)
    return v


def read_vectors():
    with open(VECTORS, encoding="ascii") as f:
        rows = [line.split(" = ") for line in f if " = " in line and not line.startswith("#")]
    return {name: bytes.fromhex(value) for name, value in rows}


class Vectors(unittest.TestCase):
    def test_client_side_matches(self):
        v = read_vectors()
        client = p.CommandClient(v["command_key"],
                                 ec.derive_private_key(int.from_bytes(v["client_private"], "big"), ec.SECP256R1()))
        self.assertEqual(client.key_exchange_request(v["client_salt"]), v["kex_request_frame"])
        client.accept_key_exchange(v["kex_response_frame"])
        self.assertEqual(client.command(*p.COMMANDS["ping"]), v["ping_frame"])
        self.assertEqual(client.open_response(v["ping_response_frame"])["payload"], v["ping_response_payload"])

    def test_file_is_current(self):
        self.assertEqual(read_vectors(), build_vectors())


class Session(unittest.TestCase):
    def setUp(self):
        self.client, self.device = p.CommandClient(KEY), Device(KEY)
        self.kex = self.device.answer(self.client.key_exchange_request())
        self.client.accept_key_exchange(self.kex)

    def test_directions_do_not_share_a_key(self):
        sent = self.client.command(*p.COMMANDS["ping"])
        with self.assertRaises(p.ProtocolError):
            self.client.open_response(sent)

    def test_response_is_accepted_once(self):
        answer = self.device.answer(self.client.command(*p.COMMANDS["ping"]))
        self.client.open_response(answer)
        with self.assertRaisesRegex(p.ProtocolError, "replay"):
            self.client.open_response(answer)

    def test_every_key_exchange_uses_a_new_salt(self):
        a, b = self.client.key_exchange_request(), self.client.key_exchange_request()
        self.assertNotEqual(a[7:23], b[7:23])

    def test_key_exchange_answer_of_another_client_is_refused(self):
        with self.assertRaisesRegex(p.ProtocolError, "authentication tag"):
            p.CommandClient(KEY).accept_key_exchange(self.kex)

    def test_wrong_command_key_is_refused(self):
        with self.assertRaisesRegex(p.ProtocolError, "decryption failed"):
            p.CommandClient(bytes(32)).accept_key_exchange(self.kex)

    def test_no_command_without_a_session(self):
        with self.assertRaisesRegex(p.ProtocolError, "no session"):
            p.CommandClient(KEY).command(0, 1)

    def test_counter_never_wraps(self):
        self.client.tx.next = 0x100000000
        with self.assertRaisesRegex(p.ProtocolError, "used up"):
            self.client.command(0, 1)


class Versions(unittest.TestCase):
    def test_notice_names_both_versions(self):
        with self.assertRaisesRegex(p.VersionMismatch, "speaks command protocol version 1, this tool version 2"):
            p.frame_decode(p.frame_encode(b"\x01", sid=0xFF, version=1))

    def test_frame_of_version_1_is_named(self):
        with self.assertRaisesRegex(p.VersionMismatch, "version 1, expected 2"):
            p.frame_decode(p.frame_encode(b"x", version=1))

    def test_damaged_frame(self):
        frame = bytearray(p.frame_encode(b"x"))
        frame[7] ^= 1
        with self.assertRaisesRegex(p.ProtocolError, "damaged"):
            p.frame_decode(bytes(frame))


class FakeGatt:
    def __init__(self, answer):
        self.answer = answer

    async def start_notify(self, _char, callback):
        self.callback = callback

    async def write_gatt_char(self, _char, frame, response):
        reply = self.answer(bytes(frame))
        if reply:
            self.callback(None, bytearray(reply))


class Tools(unittest.TestCase):
    def test_ble_tool(self):
        rsp = asyncio.run(ble_crypto_test.run(FakeGatt(Device(KEY).answer), p.CommandClient(KEY), "ping"))
        self.assertEqual(rsp["payload"], bytes(range(1, 9)))

    def test_ble_tool_names_the_version_when_old_firmware_stays_silent(self):
        with self.assertRaisesRegex(p.ProtocolError, "version 2"):
            asyncio.run(ble_crypto_test.run(FakeGatt(lambda _f: None), p.CommandClient(KEY), "ping", 0.05))

    def mqtt(self, answer, noise=()):
        commands = mqtt_crypto_test.MqttCommands(None, KEY, "t", timeout=0.2)

        def publish(topic, frame, qos):
            self.assertEqual(topic, "t/cmd")
            for payload in [*noise, answer(frame)]:
                if payload:
                    commands.on_message(None, None, types.SimpleNamespace(topic="t/rsp", payload=payload))
        commands.client = types.SimpleNamespace(publish=publish)
        return commands

    def test_mqtt_tool_connects_by_itself_and_skips_foreign_frames(self):
        other = p.CommandClient(KEY)
        foreign = Device(KEY).answer(other.key_exchange_request())
        rsp = self.mqtt(Device(KEY).answer, noise=[b"noise", foreign]).send("ping")
        self.assertEqual(rsp["status"], 0)

    def test_mqtt_tool_reports_the_version(self):
        with self.assertRaises(p.VersionMismatch):
            self.mqtt(lambda _f: p.frame_encode(b"\x01", sid=0xFF, version=1)).connect()
        with self.assertRaisesRegex(p.ProtocolError, "version 2"):
            self.mqtt(lambda _f: None).connect()

    def test_describe_sensor(self):
        payload = p.struct.pack("<ffI", 21.5, 48.25, 7)
        text = p.describe({"cluster": 1, "command": 1, "status": 0, "payload": payload})
        self.assertIn("temperature=21.50 humidity=48.25 t=7 ms", text)


if __name__ == "__main__":
    if "--write" in sys.argv:
        with open(VECTORS, "w", encoding="ascii") as out:
            out.write("# Known answers for the command channel, frame version 2 (hex).\n"
                      "# Test keys only. Written by tools/tests/test_arcana_cmd_proto.py --write;\n"
                      "# checked there and in Tests/test_command_session.cpp.\n")
            out.writelines(f"{name} = {value.hex()}\n" for name, value in build_vectors().items())
    else:
        unittest.main()
