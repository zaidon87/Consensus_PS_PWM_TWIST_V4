"""Send single-key console commands to one board and record the answers.

The port is resolved from the USB serial number. Only the keys given are
written; allowed keys are the read-only ones (u, s, t, r, h), z (reset the
timing maxima) and w (SM1: SYNC output window; no PWM output).

Arm, start, stop and clear (a, p, i, c) are accepted only with --dryrun-keys,
and only after the board itself has answered the u key with "power stage:
disabled in this image (no gate-start code)": such an image cannot drive a
gate, so a start is a DryRun (computation and communication only).

  python console_query.py --board SM1 --keys u,s,t --label first
  python console_query.py --board SM2 --keys s,t --repeat 5 --interval 1
  python console_query.py --board SM1 --listen 5      (no key written)
"""
import argparse
import datetime
import pathlib
import sys
import time

import serial
from serial.tools import list_ports

ROOT = pathlib.Path(__file__).resolve().parents[1]
BOARDS = {"SM1": "423250070032002C", "SM2": "423250070032003B"}
ALLOWED = set("ustzhrwv")
DRYRUN_KEYS = set("apic")
NO_GATE_TEXT = "disabled in this image (no gate-start code)"  # r: HRTIM read-back; w: SM1 SYNC output mode (no PWM)


def resolve(board):
    mine = [p for p in list_ports.comports() if p.serial_number == BOARDS[board]]
    if len(mine) != 1:
        sys.exit("%s: expected exactly one port, found %d" % (board, len(mine)))
    return mine[0].device


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--board", choices=sorted(BOARDS), required=True)
    parser.add_argument("--keys", default="")
    parser.add_argument("--repeat", type=int, default=1)
    parser.add_argument("--interval", type=float, default=1.0)
    parser.add_argument("--listen", type=float, default=0.0)
    parser.add_argument("--label", default="query")
    parser.add_argument("--dryrun-keys", action="store_true")
    args = parser.parse_args()
    keys = [k for k in args.keys.split(",") if k]
    for key in keys:
        if len(key) == 1 and key in DRYRUN_KEYS and args.dryrun_keys:
            continue
        if len(key) != 1 or key not in ALLOWED:
            sys.exit("key %r is not allowed by this tool" % key)

    device = resolve(args.board)
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    out_dir = ROOT / "validation_results" / "hardware"
    out_dir.mkdir(parents=True, exist_ok=True)
    out = out_dir / ("%s_console_%s_%s.txt" % (stamp, args.board.lower(), args.label))
    captured = []

    def note(text):
        captured.append(text)
        print(text, end="")

    handle = serial.Serial()
    handle.port = device
    handle.baudrate = 115200
    handle.timeout = 0.1
    handle.write_timeout = 2
    handle.dtr = True
    handle.rts = False
    handle.open()
    try:
        note("### %s on %s, opened %s UTC\n" % (args.board, device, stamp))

        def drain(seconds):
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                data = handle.read(4096)
                if data:
                    note(data.decode("ascii", errors="replace"))

        drain(max(args.listen, 0.5))
        if args.dryrun_keys:
            mark = len("".join(captured))
            note("\n### key 'u' (no-gate check before a/p/i/c)\n")
            handle.write(b"u")
            drain(1.0)
            if NO_GATE_TEXT not in "".join(captured)[mark:]:
                note("\n### REFUSED: the image did not report a disabled power stage\n")
                out.write_text("".join(captured), encoding="utf-8")
                sys.exit(3)
        for n in range(args.repeat):
            for key in keys:
                note("\n### key '%s' (pass %d)\n" % (key, n + 1))
                handle.write(key.encode("ascii"))
                drain(0.7)
            if n + 1 < args.repeat:
                drain(args.interval)
    finally:
        handle.close()
    out.write_text("".join(captured), encoding="utf-8")
    print("\nSaved:", out)


if __name__ == "__main__":
    main()
