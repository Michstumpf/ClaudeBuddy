"""Add a WiFi network to the Buddy over USB, asking for the password without echoing it.

    ~/.platformio/penv/bin/python firmware/tools/add_wifi.py "MS_WIFI"
    ~/.platformio/penv/bin/python firmware/tools/add_wifi.py --forget "OLD_WIFI"

The Buddy keeps up to 5 networks and tries them in turn; it restarts after
saving. Needs pyserial (PlatformIO's Python has it) and the board on USB.
"""

import argparse
import getpass
import json
import sys
import time

import serial

parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
parser.add_argument("ssid")
parser.add_argument("--forget", action="store_true", help="remove the network instead")
parser.add_argument("--port", default="/dev/ttyACM0")
args = parser.parse_args()

if args.forget:
    message = {"type": "_config", "forget": args.ssid}
else:
    password = getpass.getpass(f"Password of {args.ssid} (Enter for none / keep the saved one): ")
    message = {"type": "_config", "ssid": args.ssid, "password": password}

with serial.Serial(args.port, 115200, timeout=0.2) as link:
    time.sleep(0.3)
    link.write((json.dumps(message) + "\n").encode())
    deadline = time.time() + 3
    while time.time() < deadline:
        line = link.readline().decode(errors="replace")
        if "config saved" in line:
            print("Saved; the Buddy is restarting.")
            sys.exit(0)
print("No answer from the Buddy. Is it on USB at", args.port, "?", file=sys.stderr)
sys.exit(1)
