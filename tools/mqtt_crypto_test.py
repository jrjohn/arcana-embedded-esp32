#!/usr/bin/env python3
"""
MQTT Crypto Test — ESP32 command channel over MQTT (WSS, AES-256-CCM + protobuf).

Runs the ECDH P-256 key exchange, then sends one command in the session. The protocol is in
arcana_cmd_proto.py. Tool and firmware must speak the same protocol version; the tool says so
when they do not.

Usage:
  export ARCANA_PSK=<64-hex>            # must match firmware CONFIG_CMD_ENCRYPTION_PSK
  python3 tools/mqtt_crypto_test.py                    # key exchange + ping
  python3 tools/mqtt_crypto_test.py --cmd sensor
  python3 tools/mqtt_crypto_test.py --device-key <64-hex>   # registered device

Environment: MQTT_BROKER, MQTT_PORT, MQTT_USER, MQTT_PASS.
"""

import argparse
import os
import queue
import ssl
import sys
import time

from arcana_cmd_proto import (COMMANDS, NO_ANSWER, CommandClient, ProtocolError, VersionMismatch,
                              describe, load_command_key)

BROKER = os.environ.get("MQTT_BROKER", "mqtt.example.com")
PORT = int(os.environ.get("MQTT_PORT", "443"))


class MqttCommands:
    """A command session over an MQTT client: publishes to <prefix>/cmd, reads <prefix>/rsp."""

    def __init__(self, client, key, prefix="arcana", timeout=15):
        self.client = client
        self.key = key
        self.topic_cmd = prefix + "/cmd"
        self.topic_rsp = prefix + "/rsp"
        self.timeout = timeout
        self.frames = queue.Queue()
        self.session = None

    def on_message(self, _client, _userdata, msg):
        if msg.topic == self.topic_rsp:
            self.frames.put(bytes(msg.payload))

    def _exchange(self, frame, accept):
        """Publish, then take the first frame that accept() takes. The topic is shared, so
        frames that belong to someone else are skipped."""
        self.client.publish(self.topic_cmd, frame, qos=0)
        deadline = time.monotonic() + self.timeout
        reason = NO_ANSWER
        while (left := deadline - time.monotonic()) > 0:
            try:
                return accept(self.frames.get(timeout=left))
            except queue.Empty:
                break
            except VersionMismatch:
                raise
            except ProtocolError as e:
                reason = f"no usable answer ({e})"
        raise ProtocolError(reason)

    def connect(self):
        session = CommandClient(self.key)
        self._exchange(session.key_exchange_request(), session.accept_key_exchange)
        self.session = session

    def send(self, name):
        if not self.session:
            self.connect()
        return self._exchange(self.session.command(*COMMANDS[name]), self.session.open_response)


def open_mqtt(broker, port, client_id, topics, on_message):
    """Connects over WSS and subscribes. Returns the started paho client."""
    try:
        import paho.mqtt.client as mqtt
    except ImportError:
        sys.exit("pip install paho-mqtt cryptography")
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=client_id,
                         transport="websockets")
    client.username_pw_set(os.environ.get("MQTT_USER", "user"), os.environ.get("MQTT_PASS", "pass"))
    client.tls_set(cert_reqs=ssl.CERT_REQUIRED)
    client.ws_set_options(path="/mqtt")
    client.on_connect = lambda c, *_: [c.subscribe(t) for t in topics]
    client.on_message = on_message
    client.connect(broker, port, 60)
    client.loop_start()
    time.sleep(1)  # wait for subscribe
    return client


def add_arguments(parser):
    parser.add_argument("--device-key", help="per-device command key (64 hex), overrides ARCANA_PSK")
    parser.add_argument("--topic-prefix", default="arcana",
                        help="topics are <prefix>/cmd and <prefix>/rsp (default: arcana)")
    parser.add_argument("--broker", default=BROKER)
    parser.add_argument("--port", type=int, default=PORT)
    parser.add_argument("--timeout", type=int, default=15, help="response timeout (sec)")


def main():
    parser = argparse.ArgumentParser(description="MQTT Crypto Command Test")
    parser.add_argument("--cmd", default="ping", choices=COMMANDS.keys())
    add_arguments(parser)
    args = parser.parse_args()
    key = load_command_key(args.device_key)
    if not key:
        sys.exit("ERROR: provide --device-key <hex> or set ARCANA_PSK")

    commands = MqttCommands(None, key, args.topic_prefix, args.timeout)
    commands.client = open_mqtt(args.broker, args.port, "arcana_crypto_test",
                                [commands.topic_rsp], commands.on_message)
    try:
        commands.connect()
        print("[KE]  device authenticated, session established")
        print(f"[CMD] {args.cmd}: {describe(commands.send(args.cmd))}")
    except ProtocolError as e:
        sys.exit(f"ERROR: {e}")
    finally:
        commands.client.loop_stop()
        commands.client.disconnect()


if __name__ == "__main__":
    main()
