#!/usr/bin/env python3
"""
BLE Crypto Test — ESP32-S3 command channel over BLE GATT (AES-256-CCM + protobuf).

Connects over BLE (CoreBluetooth/BlueZ via bleak), runs the ECDH P-256 key exchange and sends
one command in the session. The protocol is in arcana_cmd_proto.py. Tool and firmware must
speak the same protocol version; the tool says so when they do not.

GATT (Environmental Sensing 0x181A):
  Command  0xFF10  (Write)   <- framed, encrypted CmdRequest
  Response 0xFF11  (Notify)  -> framed, encrypted CmdResponse

Usage:
  export ARCANA_PSK=<64-hex>            # must match firmware CONFIG_CMD_ENCRYPTION_PSK
  python3 tools/ble_crypto_test.py                     # key exchange + ping
  python3 tools/ble_crypto_test.py --cmd sensor
  python3 tools/ble_crypto_test.py --device-key <64-hex>   # registered device
"""

import argparse
import asyncio
import sys

from arcana_cmd_proto import (COMMANDS, NO_ANSWER, CommandClient, ProtocolError, describe,
                              load_command_key)

CMD_CHAR = "0000ff10-0000-1000-8000-00805f9b34fb"
RSP_CHAR = "0000ff11-0000-1000-8000-00805f9b34fb"
DEV_NAME = "ARCANA-ESP32S3"


async def run(gatt, session, name, timeout=12):
    """gatt: a connected bleak client. Returns the decoded response."""
    received = asyncio.Queue()
    await gatt.start_notify(RSP_CHAR, lambda _char, data: received.put_nowait(bytes(data)))

    async def round_trip(frame):
        await gatt.write_gatt_char(CMD_CHAR, frame, response=True)
        try:
            return await asyncio.wait_for(received.get(), timeout)
        except asyncio.TimeoutError:
            raise ProtocolError(NO_ANSWER) from None

    session.accept_key_exchange(await round_trip(session.key_exchange_request()))
    print("[KE]  device authenticated, session established")
    print(f"[CMD] -> {name}")
    rsp = session.open_response(await round_trip(session.command(*COMMANDS[name])))
    print(f"[CMD] <- {describe(rsp)}")
    return rsp


async def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cmd", default="ping", choices=COMMANDS.keys())
    ap.add_argument("--device-key", help="per-device command key (64 hex). Fetch from the "
                    "server: GET /api/device/<MAC>/key. Overrides ARCANA_PSK (the bootstrap PSK).")
    ap.add_argument("--addr", help="BLE address/UUID (skip scan)")
    ap.add_argument("--timeout", type=float, default=15)
    args = ap.parse_args()

    key = load_command_key(args.device_key)
    if not key:
        sys.exit("ERROR: provide --device-key <hex> or set ARCANA_PSK")
    try:
        from bleak import BleakClient, BleakScanner
    except ImportError:
        sys.exit("pip install bleak cryptography")

    addr = args.addr
    if not addr:
        print(f"Scanning for {DEV_NAME} …")
        dev = await BleakScanner.find_device_by_name(DEV_NAME, timeout=args.timeout)
        if not dev:
            sys.exit(f"not found: {DEV_NAME}")
        addr = dev.address
    async with BleakClient(addr) as gatt:
        print(f"Connected to {addr} (mtu≈{getattr(gatt, 'mtu_size', '?')})")
        try:
            await run(gatt, CommandClient(key), args.cmd)
        except ProtocolError as e:
            sys.exit(f"ERROR: {e}")


if __name__ == "__main__":
    asyncio.run(main())
