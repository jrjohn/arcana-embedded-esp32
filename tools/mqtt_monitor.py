#!/usr/bin/env python3
"""
Arcana MQTT Monitor — prints everything under <prefix>/ and sends encrypted commands.

Type a command name (ping, info, sensor, ble_status, mqtt_status) or quit. The first command
runs the key exchange. The protocol is in arcana_cmd_proto.py.

Usage:
  export ARCANA_PSK=<64-hex>
  python3 tools/mqtt_monitor.py
"""

import argparse
import sys
import time

from arcana_cmd_proto import COMMANDS, ProtocolError, describe, load_command_key
from mqtt_crypto_test import MqttCommands, add_arguments, open_mqtt


def main():
    parser = argparse.ArgumentParser(description="Arcana MQTT Monitor")
    add_arguments(parser)
    args = parser.parse_args()
    key = load_command_key(args.device_key)
    if not key:
        sys.exit("ERROR: provide --device-key <hex> or set ARCANA_PSK")

    commands = MqttCommands(None, key, args.topic_prefix, args.timeout)

    def on_message(client, userdata, msg):
        commands.on_message(client, userdata, msg)
        if msg.topic not in (commands.topic_rsp, commands.topic_cmd):
            print(f"  [{time.strftime('%H:%M:%S')}] {msg.topic}: {msg.payload[:80]}")

    commands.client = open_mqtt(args.broker, args.port, "arcana_monitor",
                                [args.topic_prefix + "/#"], on_message)
    print(f"Broker {args.broker}:{args.port} (WSS). Commands: {', '.join(COMMANDS)}, quit")
    try:
        for line in sys.stdin:
            name = line.strip().lower()
            if name in ("quit", "q"):
                break
            if name and name not in COMMANDS:
                print(f"  Unknown command: {name}")
            elif name:
                try:
                    print(f"  {describe(commands.send(name))}")
                except ProtocolError as e:
                    commands.session = None   # e.g. the device restarted: next command starts anew
                    print(f"  ERROR: {e}")
    except KeyboardInterrupt:
        pass
    finally:
        commands.client.loop_stop()
        commands.client.disconnect()


if __name__ == "__main__":
    main()
