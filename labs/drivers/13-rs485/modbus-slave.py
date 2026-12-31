#!/usr/bin/env python3
"""A Modbus RTU thermometer: the other end of the RS485 line of this lab.

It answers "read holding registers" (function 3) for register 0, the
temperature in tenths of a degree, signed. PORT is the unix socket of a QEMU
serial port or a serial device such as /dev/ttyUSB0 (9600 8N1 by default).

The control file is read again for every request. It holds one line:

    <degrees> [<fault> [<count>]]

such as "23.5", "-10.5 split" or "25 crc 1". With a count, only that many
requests after the line has changed get the fault. The faults:

    crc        the reply has a wrong checksum
    silent     there is no reply
    exception  the reply is exception 4, "server device failure"
    split      the reply arrives in pieces, 20 ms apart
    garbage    noise arrives before the reply
"""

import argparse
import os
import socket
import stat
import sys
import termios
import time
import tty

READ_HOLDING = 3
FAULTS = ("crc", "silent", "exception", "split", "garbage")


def crc16(data):
    """CRC-16/MODBUS: polynomial 0x8005 bit-reversed, initial value 0xffff."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xA001 if crc & 1 else 0)
    return crc


def frame(data):
    """Append the checksum, low byte first."""
    return data + crc16(data).to_bytes(2, "little")


def open_port(path, baud):
    """Return a file descriptor for the socket or the serial device."""
    if stat.S_ISSOCK(os.stat(path).st_mode):
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sock.connect(path)
        return sock.detach()
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
    tty.setraw(fd)
    attributes = termios.tcgetattr(fd)
    speed = getattr(termios, f"B{baud}")
    attributes[2] &= ~(termios.CSTOPB | termios.PARENB | termios.CRTSCTS)
    attributes[2] |= termios.CLOCAL | termios.CREAD
    attributes[4] = attributes[5] = speed
    termios.tcsetattr(fd, termios.TCSANOW, attributes)
    return fd


class Control:
    """The control file and how often its current line has been used."""

    def __init__(self, path):
        self.path = path
        self.line = None
        self.used = 0

    def next(self):
        """The temperature in tenths and the fault for one request."""
        line = "23.5"
        if self.path:
            with open(self.path, encoding="ascii") as file:
                line = file.read().strip() or line
        if line != self.line:
            self.line, self.used = line, 0
        self.used += 1
        words = line.split()
        tenths = round(float(words[0]) * 10)
        fault = words[1] if len(words) > 1 else None
        if fault and fault not in FAULTS:
            sys.exit(f"unknown fault '{fault}', expected one of {', '.join(FAULTS)}")
        if len(words) > 2 and self.used > int(words[2]):
            fault = None
        return tenths, fault


def answer(fd, request, tenths, fault):
    """Send the reply to a request that has a good checksum."""
    address, function = request[0], request[1]
    first = int.from_bytes(request[2:4], "big")
    count = int.from_bytes(request[4:6], "big")

    if fault == "silent":
        return
    if fault == "exception":
        reply = frame(bytes([address, function | 0x80, 4]))
    elif function != READ_HOLDING:
        reply = frame(bytes([address, function | 0x80, 1]))  # illegal function
    elif first != 0 or count != 1:
        reply = frame(bytes([address, function | 0x80, 2]))  # illegal address
    else:
        value = tenths.to_bytes(2, "big", signed=True)
        reply = frame(bytes([address, function, len(value)]) + value)

    if fault == "crc":
        reply = reply[:-1] + bytes([reply[-1] ^ 0x01])
    if fault == "garbage":
        # The noise holds the address too: that alone does not start a reply.
        reply = bytes([0x00, 0xFF, address, 0x7F]) + reply
    if fault == "split":
        for start in range(0, len(reply), 2):
            os.write(fd, reply[start : start + 2])
            time.sleep(0.02)
    else:
        os.write(fd, reply)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("port", help="unix socket of QEMU, or a serial device")
    parser.add_argument("--address", type=int, default=17, help="default: %(default)s")
    parser.add_argument("--baud", type=int, default=9600, help="default: %(default)s")
    parser.add_argument("--control", help="file with temperature and fault")
    args = parser.parse_args()

    fd = open_port(args.port, args.baud)
    control = Control(args.control)
    print(f"answering as slave {args.address} on {args.port}", flush=True)
    pending = b""
    while data := os.read(fd, 64):
        pending += data
        # A request for function 3 is 8 bytes. Drop bytes until one fits.
        while len(pending) >= 8:
            request = pending[:8]
            if request[0] != args.address or crc16(request) != 0:
                print(f"ignored {pending[:1].hex()}", flush=True)
                pending = pending[1:]
                continue
            pending = pending[8:]
            tenths, fault = control.next()
            print(f"request {request.hex(' ')}: {fault or 'ok'}", flush=True)
            answer(fd, request, tenths, fault)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
