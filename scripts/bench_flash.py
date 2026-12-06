"""Load one Consensus image on one registered board
(MMC_10_BOARDS_CONSENSUS.md).

  python scripts/bench_flash.py --module 3 --stage consensus     # checks only
  python scripts/bench_flash.py --module 3 --stage consensus --mcumgr <path> \
      --execute --approval-ref "A. Haas, bench session 2026-12-10"
  python scripts/bench_flash.py --status

Without --execute the tool only checks: the image is verified offline and the
USB enumeration is read; no port is opened. Hardware operations need --execute, --mcumgr and
--approval-ref (who decided to load this image, and when).

With --execute, one board per call, nothing is retried:
  1. offline verification (scripts/bench_common.py: UID constant of THIS
     board in the image, role, signature, no MCUboot self-confirmation,
     gate-start code exactly when the stage uses the power stage);
  2. the port is resolved from the board UID registered in include/boards.hpp
     (never from a COM name);
  3. one CDC 1200-baud transition: the board restarts into MCUboot;
  4. image list: slot 0 must be bootable, active and confirmed;
  5. upload to slot 1; slot 1 must then hold the image digest;
  6. slot 1 is marked for ONE test boot; reset.
The image is a TEST image, exactly as in scripts/flash_test_image.py: it runs
until the board restarts (reset or loss of its 6 V supply), then the firmware
that was on the board before returns. Keep the 6 V auxiliary supplies on
between loading and testing. This is deliberate: after a power cycle no board
can drive a gate with a bench image.

  --reload     the board is still running an earlier test image: first send
               it back to its previous firmware (MCUboot revert), then load.
  --permanent  mark the image permanent instead (survives restarts; replaces
               the firmware that was on the board). NOT exercised on hardware
               yet; the mcumgr command is `image confirm <digest>`.

The sequence and the mcumgr parameters are those of flash_test_image.py,
which was used on the two boards of the V4 session. Differences: any
registered board, bench environments (power stage included), and no
"preserved original firmware" digest check on slot 0. Evidence of every call
is written under bench/logs/.
"""
import argparse
import datetime
import json
import pathlib
import re
import subprocess
import sys
import time

import bench_common as bc

STATE_FILE = bc.BENCH_DIR / "flash_state.json"
ALLOWED_MGMT = {("image", "list"), ("image", "upload"), ("image", "test"),
                ("image", "confirm"), ("reset",)}


def utc_now():
    return datetime.datetime.now(datetime.timezone.utc).isoformat()


def parse_image_list(text):
    slots, current = {}, None
    for line in text.splitlines():
        match = re.match(r"\s*image=(\d+) slot=(\d+)", line)
        if match:
            current = int(match.group(2))
            slots[current] = {"flags": [], "hash": None, "bootable": None}
            continue
        if current is None:
            continue
        match = re.match(r"\s*(bootable|flags|hash):\s*(.*)$", line)
        if match:
            key, value = match.group(1), match.group(2).strip()
            if key == "flags":
                slots[current]["flags"] = value.split()
            elif key == "bootable":
                slots[current]["bootable"] = value == "true"
            else:
                slots[current][key] = value
    return slots


class Session:
    def __init__(self, module, uid, mcumgr, out):
        self.module, self.uid, self.mcumgr, self.out = module, uid, mcumgr, out

    def log(self, event, **fields):
        record = {"utc": utc_now(), "board": "SM%d" % self.module, "event": event}
        record.update(fields)
        with (self.out / "events.jsonl").open("a") as handle:
            handle.write(json.dumps(record) + "\n")
        print(json.dumps(record))

    def port(self):
        serial_number, device, hwid = bc.port_of_uid(self.uid)
        return {"device": device, "usb_serial": serial_number, "hwid": hwid}

    def mgmt(self, *command, timeout=60):
        if (tuple(command[:2]) not in ALLOWED_MGMT
                and tuple(command[:1]) not in ALLOWED_MGMT):
            raise bc.BenchError("MCUmgr command not permitted: %s" % " ".join(command))
        connstring = "dev=%s,baud=115200,mtu=128" % self.port()["device"]
        return subprocess.run([str(self.mcumgr), "--conntype", "serial",
                               "--connstring", connstring, *command],
                              capture_output=True, text=True, timeout=timeout)

    def slots(self, label):
        result = self.mgmt("image", "list")
        (self.out / ("slots_%s.txt" % label)).write_text(result.stdout + result.stderr)
        if result.returncode != 0:
            raise bc.BenchError("image list failed (%s)" % label)
        slots = parse_image_list(result.stdout)
        self.log("image_list", label=label, slots=slots)
        return slots

    @staticmethod
    def slot0_ok(slots):
        slot0 = slots.get(0)
        return (slot0 is not None and slot0["bootable"] is True
                and set(slot0["flags"]) == {"active", "confirmed"})

    def wait_port(self, seconds):
        deadline = time.monotonic() + seconds
        while True:
            try:
                return self.port()
            except bc.BenchError:
                if time.monotonic() > deadline:
                    raise bc.BenchError("board did not re-enumerate on USB")
                time.sleep(0.25)

    def enter_bootloader(self):
        import serial
        port = self.port()
        self.log("bootloader_entry", method="one CDC 1200-baud transition", **port)
        try:
            handle = serial.Serial()
            handle.port = port["device"]
            handle.baudrate = 115200
            handle.dtr = False
            handle.rts = False
            handle.timeout = 0.2
            handle.open()
            try:
                handle.baudrate = 1200
            finally:
                try:
                    handle.close()
                except Exception:
                    pass
        except Exception as exc:  # the device disappearing here is expected
            self.log("bootloader_entry_port_event", detail=repr(exc))
        time.sleep(1.5)
        after = self.wait_port(15)
        time.sleep(1.5)
        self.log("bootloader_entry_done", **after)

    def run(self, evidence, reload_first, permanent):
        digest = evidence["embedded_digest"]
        self.enter_bootloader()
        before = self.slots("before_upload")
        if not self.slot0_ok(before):
            if not reload_first:
                raise bc.BenchError(
                    "slot 0 is %s: the board is probably still running an earlier "
                    "test image. Repeat with --reload, or restart the board by hand."
                    % before.get(0))
            # MCUboot reverts an unconfirmed image at the next start.
            result = self.mgmt("reset")
            self.log("revert_reset", returncode=result.returncode)
            time.sleep(30.0)
            self.wait_port(30)
            self.enter_bootloader()
            before = self.slots("before_upload_after_revert")
            if not self.slot0_ok(before):
                raise bc.BenchError("slot 0 is still %s after the revert; restart "
                                    "the board by hand" % before.get(0))
        previous = before[0]["hash"]
        slot1 = before.get(1)
        if slot1 is not None and slot1["flags"]:
            raise bc.BenchError("slot 1 has flags %s; refusing to overwrite"
                                % slot1["flags"])
        self.log("upload_start", slot0_previous_firmware=previous,
                 slot1_previous=slot1, digest=digest)
        with (self.out / "upload.txt").open("w") as progress:
            process = subprocess.Popen(
                [str(self.mcumgr), "--conntype", "serial", "--connstring",
                 "dev=%s,baud=115200,mtu=128" % self.port()["device"], "image",
                 "upload", evidence["image"]],
                stdout=progress, stderr=subprocess.STDOUT)
            try:
                returncode = process.wait(timeout=150)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
                raise bc.BenchError("upload stalled for 150 s; stopped (see upload.txt)")
        if returncode != 0:
            raise bc.BenchError("upload failed (exit %d)" % returncode)
        after = self.slots("after_upload")
        if not self.slot0_ok(after) or after[0]["hash"] != previous:
            raise bc.BenchError("slot 0 changed during the upload")
        if after.get(1, {}).get("hash") != digest:
            raise bc.BenchError("slot 1 does not hold the uploaded image")
        result = self.mgmt("image", "confirm" if permanent else "test", digest)
        (self.out / "mark.txt").write_text(result.stdout + result.stderr)
        if result.returncode != 0:
            raise bc.BenchError("image %s failed" % ("confirm" if permanent else "test"))
        marked = self.slots("after_mark")
        flags = marked.get(1, {}).get("flags") or []
        wanted = {"pending", "permanent"} if permanent else {"pending"}
        if set(flags) != wanted:
            raise bc.BenchError("slot 1 flags are %s, expected %s"
                                % (flags, sorted(wanted)))
        result = self.mgmt("reset")
        (self.out / "reset.txt").write_text(result.stdout + result.stderr)
        self.log("reset_requested", returncode=result.returncode,
                 note=("permanent image" if permanent else
                       "test image: the previous firmware returns at the next restart"))
        time.sleep(3.0)
        self.log("after_reset", **self.wait_port(30))


def record_state(module, environment, stage, digest, permanent):
    bc.BENCH_DIR.mkdir(exist_ok=True)
    state = json.loads(STATE_FILE.read_text()) if STATE_FILE.exists() else {}
    state["SM%d" % module] = {"environment": environment, "stage": stage,
                              "digest": digest, "loaded_utc": utc_now(),
                              "kind": "permanent" if permanent else "test image"}
    STATE_FILE.write_text(json.dumps(state, indent=2, sort_keys=True) + "\n")


def print_status():
    if not STATE_FILE.exists():
        print("No image was loaded with this tool yet.")
        return 0
    state = json.loads(STATE_FILE.read_text())
    stages = set()
    print("Last image LOADED per board (a test image is gone after a restart):")
    for module in bc.MODULES:
        entry = state.get("SM%d" % module)
        if entry:
            stages.add(entry["stage"])
            print("  SM%-3d %-24s %-11s %s" % (module, entry["environment"],
                                               entry["kind"], entry["loaded_utc"]))
        else:
            print("  SM%-3d -" % module)
    missing = [m for m in bc.MODULES if "SM%d" % m not in state]
    if missing:
        print("NOT READY: no image loaded on %s" % ", ".join("SM%d" % m for m in missing))
        return 1
    if len(stages) != 1:
        print("NOT READY: the boards hold different stages (%s). Every board must "
              "run the same stage." % ", ".join(sorted(stages)))
        return 1
    print("All ten boards were loaded with stage '%s'. Confirm on each console "
          "with the u key." % stages.pop())
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--module", type=int, choices=list(bc.MODULES))
    parser.add_argument("--stage", choices=sorted(bc.STAGES))
    parser.add_argument("--mcumgr", type=pathlib.Path)
    parser.add_argument("--execute", action="store_true")
    parser.add_argument("--approval-ref", default="")
    parser.add_argument("--reload", action="store_true")
    parser.add_argument("--permanent", action="store_true")
    parser.add_argument("--status", action="store_true")
    args = parser.parse_args()
    if args.status:
        sys.exit(print_status())
    if args.module is None or args.stage is None:
        parser.error("--module and --stage are required")

    environment = bc.env_name(args.stage, args.module)
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    mode = "execute" if args.execute else "dryrun"
    out = bc.BENCH_DIR / "logs" / ("%s_flash_sm%d_%s_%s"
                                   % (stamp, args.module, environment, mode))
    out.mkdir(parents=True, exist_ok=False)
    status = "completed"
    session = None
    try:
        registry = bc.read_registry()
        uid = registry[args.module]["uid"]
        session = Session(args.module, uid, args.mcumgr, out)
        evidence = bc.verify_image(args.stage, args.module, registry, check_sums=True)
        (out / "image_verification.json").write_text(json.dumps(evidence, indent=2))
        session.log("image_verified", **evidence)
        session.log("usb_enumeration", **session.port())
        if not args.execute:
            session.log("dry_run_complete", note="no port opened")
        else:
            if not args.approval_ref.strip():
                raise bc.BenchError("--approval-ref is required with --execute")
            if not args.mcumgr or not args.mcumgr.is_file():
                raise bc.BenchError("--mcumgr <path to the mcumgr executable> is required")
            session.log("authorized", approval_ref=args.approval_ref,
                        mcumgr_sha256=bc.sha256_file(args.mcumgr),
                        power_stage=evidence["power_stage"],
                        kind="permanent" if args.permanent else "test image")
            session.run(evidence, args.reload, args.permanent)
            record_state(args.module, environment, args.stage,
                         evidence["embedded_digest"], args.permanent)
    except bc.BenchError as exc:
        status = "refused"
        message = {"utc": utc_now(), "event": "STOP", "reason": str(exc)}
        with (out / "events.jsonl").open("a") as handle:
            handle.write(json.dumps(message) + "\n")
        print(json.dumps(message))
    except Exception as exc:  # unexpected: stop, never retry
        status = "error"
        message = {"utc": utc_now(), "event": "STOP",
                   "reason": "unexpected error: %r" % (exc,)}
        with (out / "events.jsonl").open("a") as handle:
            handle.write(json.dumps(message) + "\n")
        print(json.dumps(message))
    (out / "summary.json").write_text(json.dumps(
        {"utc": utc_now(), "status": status, "mode": mode, "module": args.module,
         "environment": environment}, indent=2))
    print("Evidence:", out)
    sys.exit(0 if status == "completed" else 2)


if __name__ == "__main__":
    main()
