#!/usr/bin/env python3
"""VXB2 cross-check between the firmware and the companion website.

Builds crosscheck.cpp against lib/BleLink/BleFraming.cpp (host compiler) and
runs crosscheck.mjs against the website's src/transport/ble/framing.ts
(Node 22, --experimental-transform-types), then checks, in both directions:

  1. encoding: both sides produce byte-identical frames for the same message,
     frame size and counter (plus the shared test vector);
  2. decoding across: frames built by the firmware are reassembled by the
     website and the reverse, back to the original message;
  3. errors: missing, duplicate, out-of-order, lost final and orphan
     fragments, other versions, reserved bits, oversize messages: the
     expected result sequence on both sides;
  4. differential fuzz: randomly damaged frame streams give the same result
     sequence on both sides.

Usage: python3 -I tools/ble_crosscheck/run_crosscheck.py <companion repo> [node]
(on macOS with Command Line Tools, set SDKROOT as for `pio test -e native`).
Exit status 0 only if every check passed. Touches no board.
"""
import os
import random
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CAPACITY = 4096


def build_firmware_side(workdir):
    exe = os.path.join(workdir, "crosscheck")
    subprocess.run(
        ["c++", "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
         "-I", os.path.join(ROOT, "lib", "BleLink"), "-I", os.path.join(ROOT, "lib", "Common"),
         os.path.join(HERE, "crosscheck.cpp"), os.path.join(ROOT, "lib", "BleLink", "BleFraming.cpp"),
         "-o", exe],
        check=True)
    return [exe]


def run(cmd, lines):
    p = subprocess.run(cmd, input="\n".join(lines) + "\n", capture_output=True, text=True, check=True)
    return p.stdout.splitlines()


def frames_of(line):
    return [] if line == "-" else line.split(" ")


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    framing_ts = os.path.join(os.path.abspath(sys.argv[1]), "src", "transport", "ble", "framing.ts")
    node = sys.argv[2] if len(sys.argv) > 2 else "node"
    with tempfile.TemporaryDirectory() as tmp:
        fw = build_firmware_side(tmp)
        web = [node, "--experimental-transform-types", "--no-warnings",
               os.path.join(HERE, "crosscheck.mjs"), framing_ts]
        failures = []
        checks = 0

        def check(label, ok):
            nonlocal checks
            checks += 1
            if not ok:
                failures.append(label)

        rng = random.Random(20261103)

        # 1. Encoding.
        cases = []
        for length in (1, 2, 15, 16, 17, 26, 100, 480, 1000, 4000):
            for frame in (5, 6, 20, 23, 100, 182, 244, 509, 512):
                for counter in (0, 7, 255):
                    cases.append((frame, counter, bytes(rng.randrange(256) for _ in range(length))))
        cases.append((4, 1, b"x"))     # no room for payload: no frames
        cases.append((20, 1, b""))     # empty message: no frames
        enc = ["E %d %d %s" % (f, c, m.hex()) for f, c, m in cases]
        fw_enc, web_enc = run(fw, enc), run(web, enc)
        check("encode: same number of outputs", len(fw_enc) == len(web_enc) == len(enc))
        for i, (a, b) in enumerate(zip(fw_enc, web_enc)):
            check("encode case %d identical" % i, a == b)
        ping = b'{"v":1,"id":1,"op":"ping"}'
        shared = run(fw, ["E 20 7 " + ping.hex()]) + run(web, ["E 20 7 " + ping.hex()])
        expected = ["2107 0000".replace(" ", "") + ping[:16].hex() + " " + "2207" + "0001" + ping[16:].hex()]
        check("shared vector (firmware)", shared[0] == expected[0])
        check("shared vector (website)", shared[1] == expected[0])

        # 2. Decoding across: each side's frames, the other side's reassembler.
        for producer, consumer, label in ((fw_enc, web, "firmware->website"), (web_enc, fw, "website->firmware")):
            feed, want = [], []
            for (frame, counter, msg), line in zip(cases, producer):
                frames = frames_of(line)
                if not frames or len(msg) > CAPACITY:
                    continue
                feed.append("R")
                want.append("ok")
                for j, fr in enumerate(frames):
                    feed.append("F " + fr)
                    want.append("message:" + msg.hex() if j == len(frames) - 1 else "partial")
            got = run(consumer, feed)
            check(label + ": %d messages reassembled" % feed.count("R"), got == want)

        # 3. Error scenarios with expected results.
        def frag(counter, index, start, end, payload=b"ab", version=2, reserved=0):
            head = (version << 4) | reserved | (1 if start else 0) | (2 if end else 0)
            return "F " + bytes([head, counter, index >> 8, index & 0xFF]).hex() + payload.hex()

        def msg4(c):  # a 4-fragment message
            return [frag(c, i, i == 0, i == 3, bytes([0x61 + i]) * 2) for i in range(4)]

        whole = "message:" + b"aabbccdd".hex()
        m = msg4(1)
        scenarios = {
            "missing middle": ([m[0], m[1], m[3], m[2]] + msg4(2),
                               ["partial", "partial", "missing", "discarded", "partial", "partial", "partial", whole]),
            "duplicate": ([m[0], m[1], m[1], m[2], m[3]] + msg4(2),
                          ["partial", "partial", "duplicate", "discarded", "discarded",
                           "partial", "partial", "partial", whole]),
            "repeated start": ([m[0], m[0], m[1]], ["partial", "duplicate", "discarded"]),
            "out of order": ([m[0], m[2], m[1], m[3]], ["partial", "missing", "discarded", "discarded"]),
            "lost final, abandoned": ([m[0], m[1], m[2], "A", m[3]] + msg4(2),
                                      ["partial", "partial", "partial", "ok", "discarded",
                                       "partial", "partial", "partial", whole]),
            "lost final, next START": ([m[0], m[1], m[2]] + msg4(2),
                                       ["partial", "partial", "partial", "partial", "partial", "partial", whole]),
            "orphan continuation": ([m[1], m[2], m[3]] + msg4(2),
                                    ["outOfSequence", "discarded", "discarded",
                                     "partial", "partial", "partial", whole]),
            "other counter mid-message": ([m[0], frag(9, 1, False, False)], ["partial", "outOfSequence"]),
            "version 1 frame": (["F 1301" + b"hi".hex(), "F 13"], ["badVersion", "badVersion"]),
            "version 3 frame": ([frag(1, 0, True, True, version=3)], ["badVersion"]),
            "reserved bits": ([frag(1, 0, True, True, reserved=4), frag(1, 0, True, True, reserved=8)],
                              ["badHeader", "badHeader"]),
            "short and empty": (["F 2301" + "0000", "F "], ["badHeader", "badHeader"]),
            "START with index": ([frag(1, 5, True, False)], ["badHeader"]),
            "single frame": ([frag(3, 0, True, True, b"{}")], ["message:" + b"{}".hex()]),
            "too large": ([frag(1, i, i == 0, False, b"z" * 508) for i in range(9)] + msg4(2),
                          ["partial"] * 8 + ["tooLarge"] + ["partial", "partial", "partial", whole]),
        }
        for label, (feed, want) in scenarios.items():
            a, b = run(fw, ["R"] + feed)[1:], run(web, ["R"] + feed)[1:]
            check("scenario '%s' (firmware)" % label, a == want)
            check("scenario '%s' (website)" % label, b == want)
            if a != want or b != want:
                print("  %s\n    want %s\n    fw   %s\n    web  %s" % (label, want, a, b))

        # 4. Differential fuzz: damaged streams of valid messages.
        fuzz = []
        for _ in range(3000):
            msg = bytes(rng.randrange(256) for _ in range(rng.randrange(1, 120)))
            fuzz.append("E %d %d %s" % (rng.choice((6, 20, 40)), rng.randrange(256), msg.hex()))
        stream = []
        for line in run(fw, fuzz):
            frames = frames_of(line)
            ops = ["F " + f for f in frames]
            roll = rng.random()
            if roll < 0.15 and len(ops) > 1:
                del ops[rng.randrange(len(ops))]
            elif roll < 0.30 and ops:
                k = rng.randrange(len(ops))
                ops.insert(k, ops[k])
            elif roll < 0.45 and len(ops) > 2:
                k = rng.randrange(len(ops) - 1)
                ops[k], ops[k + 1] = ops[k + 1], ops[k]
            elif roll < 0.55 and ops:
                k = rng.randrange(len(ops))
                b = bytearray.fromhex(ops[k][2:])
                b[rng.randrange(min(4, len(b)))] ^= 1 << rng.randrange(8)
                ops[k] = "F " + b.hex()
            elif roll < 0.60:
                ops.insert(rng.randrange(len(ops) + 1), "A")
            stream += ops
        a, b = run(fw, stream), run(web, stream)
        same = sum(1 for x, y in zip(a, b) if x == y)
        check("fuzz: %d operations give identical results (%d identical)" % (len(stream), same),
              len(a) == len(b) == len(stream) and same == len(stream))
        messages = sum(1 for x in a if x.startswith("message:"))

        print("VXB2 cross-check: %d checks, %d failed" % (checks, len(failures)))
        print("  %d encode cases, %d error scenarios, %d fuzz operations (%d messages completed)"
              % (len(cases), len(scenarios), len(stream), messages))
        for f in failures:
            print("  FAILED: " + f)
        sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
