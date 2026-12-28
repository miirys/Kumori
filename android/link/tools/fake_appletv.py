#!/usr/bin/env python3
"""Pretends to be Kumori on an Apple TV, so Kumori Link can be tested from a computer.

    python3 fake_appletv.py 192.168.1.20 [--rumble]

Prints every controller state the box sends, and button states it missed, and answers its pings. With --rumble, holding A on a
controller runs its motors.
"""
import argparse, socket, struct, time

PORT = 47820
HELLO, INFO, STATE, PING, PONG, BYE, RUMBLE = 1, 2, 3, 4, 5, 6, 7
A = 0x1000

def packet(kind, body=b""):
    return b"KL\x01" + bytes([kind]) + body

def listen(s, box, rumble):
    name = b"fake Apple TV"
    session = int(time.time()) & 0xFFFFFFFF
    last_hello = 0.0
    last = {}
    held = {}
    edges = {}
    while True:
        if time.time() - last_hello > 1:
            s.sendto(packet(HELLO, struct.pack("<IH", session, len(name)) + name), box)
            last_hello = time.time()
        try:
            data, addr = s.recvfrom(512)
        except socket.timeout:
            continue
        if data[:3] != b"KL\x01" or len(data) < 4:
            continue
        kind, body = data[3], data[4:]
        if kind == INFO:
            print("INFO", body)
        elif kind == PING:
            s.sendto(packet(PONG, body), addr)
        elif kind == BYE:
            print("BYE")
        elif kind == STATE and len(body) >= 28:
            seq, t, slot, mask, flags, _, buttons, lt, rt, lx, ly, rx, ry = struct.unpack("<IQBBBBHBBhhhh", body[:28])
            now = (slot, mask, flags, buttons, lt, rt, lx, ly, rx, ry)
            if last.get(slot) != now:
                last[slot] = now
                print(f"p{slot+1} seq {seq} mask {mask:04b} flags {flags} buttons {buttons:04x} LT {lt:3} RT {rt:3} L({lx:6},{ly:6}) R({rx:6},{ry:6})")
            if len(body) >= 32:
                edge, n = struct.unpack("<HB", body[28:31])
                missed = (edge - edges.get(slot, edge) & 0xFFFF) - 1
                if 0 < missed <= n:
                    for i in reversed(range(missed)):
                        print("p%d missed buttons %04x, over %d ms ago" % (slot + 1, *struct.unpack_from("<HH", body, 32 + 4 * i)))
                if missed >= 0 or slot not in edges:
                    edges[slot] = edge
            down = bool(buttons & A)
            # Sent again with every state while held, the way a game does.
            if rumble and (down or held.get(slot)):
                level = 200 if down else 0
                s.sendto(packet(RUMBLE, struct.pack("<BBBBH", slot, level, level, 0, 1000 if down else 0)), box)
            held[slot] = down

def main():
    p = argparse.ArgumentParser(description="Pretends to be Kumori on an Apple TV.")
    p.add_argument("box", help="the box's IP address")
    p.add_argument("--rumble", action="store_true", help="run a controller's motors while its A is held")
    args = p.parse_args()
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(0.2)
    box = (args.box, PORT)
    try:
        listen(s, box, args.rumble)
    except KeyboardInterrupt:
        s.sendto(packet(BYE), box)

if __name__ == "__main__":
    main()
