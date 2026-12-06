"""Send single-key console commands to one registered board (README.md).

  python scripts/bench_console.py --module 1 --keys u,s
  python scripts/bench_console.py --module 4 --keys s,t
  python scripts/bench_console.py --module 1 --keys a,p --allow-start
  python scripts/bench_console.py --module 1 --keys i

The port is found from the board UID registered in include/boards.hpp. Each
key is written alone and the answer is printed and saved under bench/logs/.

Keys
  u identity and configuration      s status and measurements
  t timing                          r PWM timer registers
  z reset the timing maxima         h help
  i STOP (always allowed)           c clear a latched fault (when stopped)
  a arm, p start                    SM1 only, and only with --allow-start

With `a,p` the tool sends p only if the board answered "Armed"; the answer
says whether the start is a POWER start (gates driven) or a DryRun start.
Do not paste text into a serial monitor: the board reads every character as a
command.
"""
import argparse
import datetime
import sys
import time

import bench_common as bc

READ_KEYS = set("ustrzh")
STOP_KEYS = set("ic")
START_KEYS = set("ap")


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--module", type=int, choices=list(bc.MODULES), required=True)
    parser.add_argument("--keys", required=True, help="comma-separated, e.g. u,s,t")
    parser.add_argument("--allow-start", action="store_true",
                        help="required for a (arm) and p (start)")
    args = parser.parse_args()
    keys = [k.strip() for k in args.keys.split(",") if k.strip()]
    try:
        for key in keys:
            if len(key) != 1 or key not in READ_KEYS | STOP_KEYS | START_KEYS:
                raise bc.BenchError("key %r is not available in this tool" % key)
            if key in START_KEYS and not args.allow_start:
                raise bc.BenchError("key %r starts the converter: add --allow-start" % key)
            if key in START_KEYS and args.module != 1:
                raise bc.BenchError("arm and start are commands of SM1")
        registry = bc.read_registry()
        uid = registry[args.module]["uid"]
        if uid == 0:
            raise bc.BenchError("SM%d has no registered board" % args.module)
        _serial_number, device, _hwid = bc.port_of_uid(uid)
    except bc.BenchError as exc:
        sys.exit("STOP: %s" % exc)

    import serial
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    out_dir = bc.BENCH_DIR / "logs"
    out_dir.mkdir(parents=True, exist_ok=True)
    out = out_dir / ("%s_console_sm%d.txt" % (stamp, args.module))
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
    status = 0
    try:
        handle.open()
        note("### SM%d on %s, opened %s UTC\n" % (args.module, device, stamp))

        def drain(seconds):
            text = ""
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                data = handle.read(4096)
                if data:
                    chunk = data.decode("ascii", errors="replace")
                    text += chunk
                    note(chunk)
            return text

        drain(0.5)
        for key in keys:
            note("\n### key '%s'\n" % key)
            handle.write(key.encode("ascii"))
            answer = drain(0.7)
            if key == "a" and "Armed" not in answer:
                note("\n### not armed: p is not sent (see the s key on SM1)\n")
                status = 3
                break
    except serial.SerialException as exc:
        note("\n### serial port error: %r\n" % (exc,))
        status = 2
    finally:
        try:
            handle.close()
        except Exception:
            pass
    out.write_text("".join(captured), encoding="utf-8")
    print("\nSaved:", out)
    sys.exit(status)


if __name__ == "__main__":
    main()
