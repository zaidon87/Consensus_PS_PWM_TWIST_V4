"""Register the ten boards in include/boards.hpp (MMC_10_BOARDS_CONSENSUS.md).

  python scripts/bench_register.py list
  python scripts/bench_register.py uid --module 3
  python scripts/bench_register.py uid --module 3 --usb-serial 4232500700320041
  python scripts/bench_register.py calibration --module 3 \
      --v-high 0.0667 -0.12 --i2-low 0.00463 -9.87 \
      --method "lab supply + DMM, 5 points" --operator "A. Haas"

uid          Stores the first word of the STM32 unique ID of the board that is
             plugged in (exactly one unregistered board on USB), or of the
             board named by --usb-serial / --uid-word0. Nothing is sent to
             the board: only the USB enumeration is read.
calibration  Stores the linear conversion measured ON THAT BOARD
             (value = gain * raw + offset) and marks it established. This is
             the step that unlocks the power stage of the board, so it asks
             for the method and the operator and logs them in
             bench/board_log.md. The tool never invents a value.

I2_LOW must be calibrated as the current LEAVING the VLOW2 terminal (OwnTech
buck convention). The firmware uses arm current = -I2_LOW.
"""
import argparse
import datetime
import sys

import bench_common as bc


def log(text):
    bc.BENCH_DIR.mkdir(exist_ok=True)
    path = bc.BENCH_DIR / "board_log.md"
    if not path.exists():
        path.write_text("# Bench board log\n\nWritten by scripts/bench_register.py: "
                        "one line per change of include/boards.hpp.\n\n")
    stamp = datetime.datetime.now().astimezone().isoformat(timespec="seconds")
    with path.open("a") as handle:
        handle.write("- %s  %s\n" % (stamp, text))


def command_list(_args):
    registry = bc.read_registry()
    try:
        connected = bc.connected_boards()
    except bc.BenchError as exc:
        connected = []
        print("(USB not scanned: %s)" % exc)
    by_uid = {}
    for serial_number, device, _hwid in connected:
        try:
            by_uid[bc.uid_from_usb_serial(serial_number)] = (serial_number, device)
        except bc.BenchError:
            pass
    print("module  arm    phase  UID word0   calibration      USB")
    for module in bc.MODULES:
        record = registry[module]
        upper = module <= 5
        phase = ((module - 1) % 5) * 72 + (0 if upper else 36)
        uid = "%08X" % record["uid"] if record["uid"] else "-       "
        if bc.calibration_valid(record["calibration"]):
            cal = "established"
        elif record["calibration"]:
            cal = "NOT established"
        else:
            cal = "none (locked)"
        usb = by_uid.get(record["uid"])
        print("SM%-5d %-6s %3d    %s    %-16s %s"
              % (module, "upper" if upper else "lower", phase, uid, cal,
                 "%s on %s" % usb if usb and record["uid"] else ""))
    known = {r["uid"] for r in registry.values() if r["uid"]}
    for uid, (serial_number, device) in by_uid.items():
        if uid not in known:
            print("unregistered board on USB: serial %s (UID word0 %08X) on %s"
                  % (serial_number, uid, device))
    registered = sum(1 for r in registry.values() if r["uid"])
    calibrated = sum(1 for r in registry.values() if bc.calibration_valid(r["calibration"]))
    print("%d of 10 boards registered, %d of 10 calibrated" % (registered, calibrated))


def command_uid(args):
    registry = bc.read_registry()
    if args.uid_word0:
        text = args.uid_word0.lower().replace("0x", "")
        if len(text) != 8:
            raise bc.BenchError("--uid-word0 needs 8 hex digits")
        uid, origin = int(text, 16), "given by the operator"
    elif args.usb_serial:
        uid, origin = bc.uid_from_usb_serial(args.usb_serial), "USB serial %s" % args.usb_serial.upper()
    else:
        known = {r["uid"] for r in registry.values() if r["uid"]}
        fresh = []
        for serial_number, device, _hwid in bc.connected_boards():
            candidate = bc.uid_from_usb_serial(serial_number)
            if candidate not in known:
                fresh.append((candidate, serial_number, device))
        if len(fresh) != 1:
            raise bc.BenchError(
                "expected exactly one unregistered board on USB, found %d; plug in "
                "one board at a time or use --usb-serial" % len(fresh))
        uid, origin = fresh[0][0], "USB serial %s on %s" % (fresh[0][1], fresh[0][2])
    if uid == 0:
        raise bc.BenchError("UID word 0 cannot be zero")
    for module, record in registry.items():
        if record["uid"] == uid and module != args.module:
            raise bc.BenchError("this board is already registered as SM%d" % module)
    current = registry[args.module]
    if current["uid"] == uid:
        print("SM%d already holds UID %08X; nothing changed" % (args.module, uid))
        return
    if current["uid"] != 0 and not args.replace:
        raise bc.BenchError("SM%d already holds UID %08X; use --replace to assign "
                            "another board (its calibration is then removed)"
                            % (args.module, current["uid"]))
    # A calibration belongs to one PCB: a new board starts without one.
    bc.write_registry_line(args.module, uid, None)
    log("SM%d: UID word0 set to %08X (%s)%s"
        % (args.module, uid, origin,
           "; previous board %08X and its calibration removed" % current["uid"]
           if current["uid"] else ""))
    print("SM%d -> UID %08X (%s). Calibration: none, power stage locked."
          % (args.module, uid, origin))


def command_calibration(args):
    registry = bc.read_registry()
    record = registry[args.module]
    if record["uid"] == 0:
        raise bc.BenchError("register the board of SM%d first (uid)" % args.module)
    if not args.method.strip() or not args.operator.strip():
        raise bc.BenchError("--method and --operator are required: the calibration "
                            "must have been measured on this board")
    v_gain, v_offset = args.v_high
    i_gain, i_offset = args.i2_low
    calibration = {"established": True, "v_high_gain": v_gain,
                   "v_high_offset": v_offset, "i2_low_gain": i_gain,
                   "i2_low_offset": i_offset}
    if not bc.calibration_valid(calibration):
        raise bc.BenchError("rejected: V_HIGH gain must be > 0, I2_LOW gain non-zero, "
                            "all values finite")
    # Plausibility on the 12-bit converter range. Warnings only: the operator
    # measured the board, the tool did not.
    v_full = v_gain * 4095.0 + v_offset
    v_zero = v_offset
    i_zero_raw = -i_offset / i_gain
    i_span = abs(i_gain) * 4095.0
    warnings = []
    if not 20.0 <= v_full <= 300.0:
        warnings.append("V_HIGH at full scale would be %.1f V" % v_full)
    if abs(v_zero) > 5.0:
        warnings.append("V_HIGH at raw 0 would be %.2f V" % v_zero)
    if not 0.0 < i_zero_raw < 4095.0:
        warnings.append("0 A falls outside the converter range (raw %.0f)" % i_zero_raw)
    if not 2.0 <= i_span <= 100.0:
        warnings.append("I2_LOW span would be %.1f A" % i_span)
    if i_gain < 0.0:
        warnings.append("negative I2_LOW gain: the sensor would read opposite to the "
                        "OwnTech default; make sure current LEAVING VLOW2 is positive")
    for text in warnings:
        print("WARNING: " + text)
    if warnings and not args.accept_warnings:
        raise bc.BenchError("implausible values; check them, or repeat with "
                            "--accept-warnings if they were really measured")
    bc.write_registry_line(args.module, record["uid"], calibration)
    log("SM%d (UID %08X): calibration established. V_HIGH gain %s offset %s; "
        "I2_LOW gain %s offset %s; method: %s; operator: %s%s"
        % (args.module, record["uid"], bc.c_float(v_gain), bc.c_float(v_offset),
           bc.c_float(i_gain), bc.c_float(i_offset), args.method.strip(),
           args.operator.strip(), "; warnings accepted" if warnings else ""))
    print("SM%d: calibration stored and marked established. Rebuild the images of "
          "this board." % args.module)


def command_clear_calibration(args):
    registry = bc.read_registry()
    record = registry[args.module]
    bc.write_registry_line(args.module, record["uid"], None)
    log("SM%d: calibration removed (power stage locked)" % args.module)
    print("SM%d: calibration removed; power stage locked." % args.module)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawTextHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("list").set_defaults(run=command_list)

    uid = sub.add_parser("uid")
    uid.add_argument("--module", type=int, choices=list(bc.MODULES), required=True)
    uid.add_argument("--usb-serial")
    uid.add_argument("--uid-word0")
    uid.add_argument("--replace", action="store_true")
    uid.set_defaults(run=command_uid)

    cal = sub.add_parser("calibration")
    cal.add_argument("--module", type=int, choices=list(bc.MODULES), required=True)
    cal.add_argument("--v-high", type=float, nargs=2, required=True,
                     metavar=("GAIN", "OFFSET"), help="V per LSB, V")
    cal.add_argument("--i2-low", type=float, nargs=2, required=True,
                     metavar=("GAIN", "OFFSET"), help="A per LSB, A")
    cal.add_argument("--method", required=True)
    cal.add_argument("--operator", required=True)
    cal.add_argument("--accept-warnings", action="store_true")
    cal.set_defaults(run=command_calibration)

    clear = sub.add_parser("clear-calibration")
    clear.add_argument("--module", type=int, choices=list(bc.MODULES), required=True)
    clear.set_defaults(run=command_clear_calibration)

    args = parser.parse_args()
    try:
        args.run(args)
    except bc.BenchError as exc:
        sys.exit("STOP: %s" % exc)


if __name__ == "__main__":
    main()
