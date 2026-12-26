"""Client side of the ESP32 command channel, frame version 2 (AES-256-CCM, protobuf).

Shared by ble_crypto_test.py, mqtt_crypto_test.py and mqtt_monitor.py. The firmware side is
main/share/command/{codec,security}; both sides are tested against Tests/vectors/command_v2.txt.

Frame      [AC DA][version][flags][sid][len:2 LE][payload][crc16:2 LE]
Session    payload = [counter:4 LE][ciphertext][tag:8]
           key = HKDF(ECDH secret, salt = command key, "ARCANA-SESSION-V2-C2D" or "-D2C")
Handshake  payload = [salt:16][counter:4 = 0][ciphertext][tag:8], flag 0x02
           key = HKDF(command key, salt, "ARCANA-HANDSHAKE-V2-C2D" or "-D2C")
Nonce      SHA256(key || "ARCANA")[0:9] || counter:4 LE

C2D is client to device, D2C is device to client. The command key is ARCANA_PSK, or the key
from registration; it protects only the key exchange.
"""

import hashlib
import hmac
import os
import struct

from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.ciphers.aead import AESCCM

MAGIC = b"\xAC\xDA"
VERSION_PLAIN = 0x01
VERSION = 0x02
FLAG_FIN = 0x01
FLAG_HANDSHAKE = 0x02
SID_VERSION_NOTICE = 0xFF

INFO_HANDSHAKE = {"c2d": b"ARCANA-HANDSHAKE-V2-C2D", "d2c": b"ARCANA-HANDSHAKE-V2-D2C"}
INFO_SESSION = {"c2d": b"ARCANA-SESSION-V2-C2D", "d2c": b"ARCANA-SESSION-V2-D2C"}

STATUS = {0: "OK", 1: "UnknownCommand", 2: "InvalidParam", 3: "Busy", 0xFF: "Error"}

# name -> (cluster, command); main/share/command/CommandTypes.hpp
COMMANDS = {
    "ping": (0x00, 0x01),
    "info": (0x00, 0x02),
    "sensor": (0x01, 0x01),
    "ble_status": (0x02, 0x01),
    "mqtt_status": (0x03, 0x01),
}
KEY_EXCHANGE = (0x04, 0x01)

NO_ANSWER = ("no answer. Check the command key, and that the firmware speaks command protocol "
             f"version {VERSION}: older firmware drops these frames without an answer")


class ProtocolError(Exception):
    """The frame is not valid, or not for this session."""


class VersionMismatch(ProtocolError):
    """The other side speaks another protocol version."""


# ── protobuf (CmdRequest / CmdResponse, no compiled .proto needed) ──────────
def _varint(value):
    out = b""
    while value > 0x7F:
        out += bytes([(value & 0x7F) | 0x80])
        value >>= 7
    return out + bytes([value])


def _read_varint(data, pos):
    value = shift = 0
    while pos < len(data):
        byte = data[pos]
        pos += 1
        value |= (byte & 0x7F) << shift
        if not byte & 0x80:
            return value, pos
        shift += 7
    raise ProtocolError("truncated varint")


def encode_request(cluster, command, payload=b""):
    msg = b""
    if cluster:
        msg += b"\x08" + _varint(cluster)
    if command:
        msg += b"\x10" + _varint(command)
    if payload:
        msg += b"\x1a" + _varint(len(payload)) + payload
    return msg


def decode_response(data):
    rsp = {"cluster": 0, "command": 0, "status": 0, "payload": b""}
    names = {1: "cluster", 2: "command", 3: "status", 4: "payload"}
    pos = 0
    while pos < len(data):
        tag, pos = _read_varint(data, pos)
        value, pos = _read_varint(data, pos)
        if tag & 7 == 2:
            value, pos = data[pos:pos + value], pos + value
        elif tag & 7 != 0:
            raise ProtocolError(f"unexpected wire type {tag & 7}")
        if tag >> 3 in names:
            rsp[names[tag >> 3]] = value
    return rsp


# ── frame ───────────────────────────────────────────────────────────────────
def crc16(data):
    crc = 0
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
    return crc


def frame_encode(payload, flags=FLAG_FIN, sid=0, version=VERSION):
    body = MAGIC + bytes([version, flags, sid]) + struct.pack("<H", len(payload)) + payload
    return body + struct.pack("<H", crc16(body))


def frame_decode(data, version=VERSION):
    """Returns (payload, flags, sid). Raises VersionMismatch or ProtocolError."""
    if len(data) < 9 or data[:2] != MAGIC:
        raise ProtocolError("not an Arcana frame")
    end = 7 + struct.unpack("<H", data[5:7])[0]
    if len(data) != end + 2 or crc16(data[:end]) != struct.unpack("<H", data[end:])[0]:
        raise ProtocolError("damaged frame (length or CRC)")
    payload, flags, sid = data[7:end], data[3], data[4]
    if sid == SID_VERSION_NOTICE:
        raise VersionMismatch(f"the device speaks command protocol version {payload[0]}, this tool "
                              f"version {version}. Update the older side; version {VERSION_PLAIN} is "
                              "older firmware, or firmware built without command encryption")
    if data[2] != version:
        raise VersionMismatch(f"frame of command protocol version {data[2]}, expected {version}")
    return payload, flags, sid


# ── crypto ──────────────────────────────────────────────────────────────────
def hkdf(ikm, salt, info):
    prk = hmac.new(salt, ikm, "sha256").digest()
    return hmac.new(prk, info + b"\x01", "sha256").digest()


class CcmChannel:
    """One direction: a sender or a receiver, never both."""

    def __init__(self, key):
        self.prefix = hashlib.sha256(key + b"ARCANA").digest()[:9]
        self.ccm = AESCCM(key, tag_length=8)
        self.next = 0   # next counter to send, or lowest counter to accept

    def seal(self, plain):
        if self.next > 0xFFFFFFFF:
            raise ProtocolError("counter used up, start a new session")
        counter = struct.pack("<I", self.next)
        self.next += 1
        return counter + self.ccm.encrypt(self.prefix + counter, plain, None)

    def open(self, data):
        if len(data) < 12:
            raise ProtocolError("payload too short")
        counter = struct.unpack("<I", data[:4])[0]
        if counter < self.next:
            raise ProtocolError("message was already received (replay)")
        try:
            plain = self.ccm.decrypt(self.prefix + data[:4], data[4:], None)
        except InvalidTag:
            raise ProtocolError("decryption failed: other key or changed message") from None
        self.next = counter + 1
        return plain


class CommandClient:
    """Key exchange, then commands. One object per session."""

    def __init__(self, command_key, private_key=None):
        if len(command_key) != 32:
            raise ValueError("the command key must be 32 bytes (64 hex digits)")
        self.key = command_key
        self.private = private_key or ec.generate_private_key(ec.SECP256R1())
        n = self.private.public_key().public_numbers()
        self.public = n.x.to_bytes(32, "big") + n.y.to_bytes(32, "big")
        self.tx = self.rx = None

    def key_exchange_request(self, salt=None):
        salt = salt or os.urandom(16)
        channel = CcmChannel(hkdf(self.key, salt, INFO_HANDSHAKE["c2d"]))
        sealed = channel.seal(encode_request(*KEY_EXCHANGE, self.public))
        return frame_encode(salt + sealed, FLAG_FIN | FLAG_HANDSHAKE)

    def accept_key_exchange(self, frame):
        payload, flags, _ = frame_decode(frame)
        if not flags & FLAG_HANDSHAKE:
            raise ProtocolError("not a key exchange response")
        channel = CcmChannel(hkdf(self.key, payload[:16], INFO_HANDSHAKE["d2c"]))
        rsp = decode_response(channel.open(payload[16:]))
        if rsp["status"] != 0 or len(rsp["payload"]) != 96:
            raise ProtocolError(f"key exchange refused: {STATUS.get(rsp['status'], rsp['status'])}")
        device_pub, tag = rsp["payload"][:64], rsp["payload"][64:]
        if not hmac.compare_digest(tag, hmac.new(self.key, device_pub + self.public, "sha256").digest()):
            raise ProtocolError("the authentication tag does not belong to this key exchange")
        peer = ec.EllipticCurvePublicNumbers(int.from_bytes(device_pub[:32], "big"),
                                             int.from_bytes(device_pub[32:], "big"),
                                             ec.SECP256R1()).public_key()
        shared = self.private.exchange(ec.ECDH(), peer)
        self.tx = CcmChannel(hkdf(shared, self.key, INFO_SESSION["c2d"]))
        self.rx = CcmChannel(hkdf(shared, self.key, INFO_SESSION["d2c"]))

    def command(self, cluster, command, payload=b"", sid=0):
        if not self.tx:
            raise ProtocolError("no session: run the key exchange first")
        return frame_encode(self.tx.seal(encode_request(cluster, command, payload)), sid=sid)

    def open_response(self, frame):
        payload, flags, _ = frame_decode(frame)
        if not self.rx or flags & FLAG_HANDSHAKE:
            raise ProtocolError("not a response of this session")
        return decode_response(self.rx.open(payload))


# ── shared by the command line tools ────────────────────────────────────────
def load_command_key(explicit=None):
    """--device-key, then $ARCANA_PSK, then ARCANA_PSK= in tools/.env. Returns None if absent."""
    text = explicit or os.environ.get("ARCANA_PSK", "")
    env = os.path.join(os.path.dirname(os.path.abspath(__file__)), ".env")
    if not text and os.path.exists(env):
        with open(env, encoding="utf-8") as f:
            for line in f:
                if line.startswith("ARCANA_PSK="):
                    text = line.split("=", 1)[1].strip()
    return bytes.fromhex(text) if text else None


def describe(rsp):
    line = (f"cluster=0x{rsp['cluster']:02X} cmd=0x{rsp['command']:02X} "
            f"status={STATUS.get(rsp['status'], rsp['status'])}")
    payload = rsp["payload"]
    if payload:
        line += f" payload({len(payload)}B)={payload.hex()}"
    if payload and (rsp["cluster"], rsp["command"]) == COMMANDS["sensor"] and len(payload) == 12:
        line += " temperature=%.2f humidity=%.2f t=%d ms" % struct.unpack("<ffI", payload)
    return line
