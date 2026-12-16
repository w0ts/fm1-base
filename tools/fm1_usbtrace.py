#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 w0ts
"""The USB trace of a build with fm1.toml usb_trace = true (device/usb_trace.h, usb_trace.c): the last packets given to the
computer's USB MIDI, and the same at the moment the computer stopped taking them.
  fm1_usbtrace.py --port NAME           over USB MIDI (and the key the actions need)
  fm1_usbtrace.py --net IP              over the Wi-Fi: works while USB MIDI is silent
  fm1_usbtrace.py --net IP --act flush|toggle|again --key HEX
                                        the waiting packet thrown away / and the data toggle reset / offered again"""
import argparse
import socket
import sys
import time

PORT = 21929
HEAD = [0x7D, 0x4C, 0x54]
ACTS = {"flush": 1, "toggle": 2, "again": 3}


def request(act=None, key=None):
    body = [] if act is None else [ACTS[act]] + [key >> s & 15 for s in range(28, -1, -4)]
    return bytes([0xF0, *HEAD, *body, 0xF7])


def lines_of(data):
    """the text lines in a byte stream of frames F0 7D 4C 54 <ASCII> F7"""
    out = []
    for part in bytes(data).split(b"\xf0")[1:]:
        end = part.find(b"\xf7")
        if end >= 3 and list(part[:3]) == HEAD:
            out.append(part[3:end].decode("ascii", "replace"))
    return out


def ask_net(ip, frame, tries=4, wait=1.0):
    """the answer's lines, or None: nothing came back"""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        for _ in range(tries):
            s.sendto(frame, (ip, PORT))
            data, end = b"", time.time() + wait
            while time.time() < end:
                s.settimeout(max(0.01, end - time.time()))
                try:
                    got, who = s.recvfrom(2048)
                except socket.timeout:
                    break
                if who[0] == ip:
                    data += got
                if "end" in lines_of(data):
                    return lines_of(data)
    return None


def ask_usb(port, frame, wait=3.0):
    import mido
    name = lambda names: next((n for n in names if port in n), None)
    i, o = name(mido.get_input_names()), name(mido.get_output_names())
    if not i or not o:
        raise SystemExit(f"fm1_usbtrace: no MIDI port with {port!r} in its name")
    out, end = [], time.time() + wait
    with mido.open_input(i) as inp, mido.open_output(o) as outp:
        outp.send(mido.Message("sysex", data=list(frame[1:-1])))
        while time.time() < end and "end" not in out:
            for m in inp.iter_pending():
                if m.type == "sysex" and list(m.data[:3]) == HEAD:
                    out.append(bytes(m.data[3:]).decode("ascii", "replace"))
            time.sleep(0.002)
    return out if "end" in out else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    how = ap.add_mutually_exclusive_group(required=True)
    how.add_argument("--port")
    how.add_argument("--net")
    ap.add_argument("--act", choices=sorted(ACTS))
    ap.add_argument("--key", type=lambda t: int(t, 16))
    a = ap.parse_args()
    if a.act and a.key is None:
        ap.error("--act needs --key (read over USB: --port)")
    frame = request(a.act, a.key)
    got = ask_net(a.net, frame) if a.net else ask_usb(a.port, frame)
    if got is None:
        raise SystemExit("fm1_usbtrace: no answer" + (" (not joined, a build without it, or a wrong key)" if a.net else ""))
    print("\n".join(t for t in got if t != "end"))


if __name__ == "__main__":
    sys.exit(main())
