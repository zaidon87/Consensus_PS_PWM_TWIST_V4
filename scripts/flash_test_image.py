"""Guarded MCUboot upload of one V4 image as a TEST image (slot 1 only).

Default is a dry run: offline image verification and USB enumeration only, no
port is opened. Hardware operations need --execute and --approval-ref.

What it does with --execute, one board per call, nothing retried:
  1. verify the image offline (hashes, MCUboot digest and signature, role,
     auto-confirm disabled, no output-enable code);
  2. resolve the COM port from the USB serial number (never from a COM name);
  3. one CDC 1200-baud transition: the board restarts into MCUboot;
  4. image list: slot 0 must be active + confirmed and must be the preserved
     original firmware of that board; slot 1 must not be pending;
  5. upload to slot 1; list again; slot 1 must hold the image digest;
  6. mark slot 1 for ONE test boot (not permanent); list again;
  7. reset: MCUboot boots the test image once. Because the image never
     confirms itself, the next restart returns to the original firmware.
It never confirms an image, never erases, never writes slot 0 directly.

Usage
  python flash_test_image.py --board SM1 --environment comm2_master
  python flash_test_image.py --board SM1 --environment comm2_master \
      --execute --approval-ref "user approval <date>"
"""
import argparse
import datetime
import hashlib
import json
import pathlib
import re
import struct
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
PIO = pathlib.Path.home() / ".platformio"
IMGTOOL = PIO / "packages/framework-zephyr/_pio/bootloader/mcuboot/scripts/imgtool.py"
SIGNING_KEY = PIO / "packages/framework-zephyr/_pio/bootloader/mcuboot/root-rsa-2048.pem"
NM = PIO / "packages/toolchain-gccarmnoneeabi/bin/arm-none-eabi-nm.exe"
OBJDUMP = PIO / "packages/toolchain-gccarmnoneeabi/bin/arm-none-eabi-objdump.exe"
USB_VID_PID = "2FE3:0100"
SLOT_SIZE = 0x37800

BOARDS = {
    "SM1": {"usb_serial": "423250070032002C", "module_id": 1,
            "sync_init": "initMaster", "uid_word0": "0032002c",
            # digest of the firmware preserved in slot 0 (recorded 2026-12-05)
            "original_digest":
                "590efea979956065294c53695e8dbcb8fd0f75953e6dfb43e3eb94ba84e7627f"},
    "SM2": {"usb_serial": "423250070032003B", "module_id": 2,
            "sync_init": "initSlave", "uid_word0": "0032003b",
            "original_digest":
                "b53d1b4ec4588a15a13ea5f1b5bfcce4bcdfdccd96c8e089c9f9db2c643ca8dd"},
}
CONFIRM = re.compile(r"_img_validation|boot_write_img_confirmed|"
                     r"boot_set_confirmed|boot_is_img_confirmed")
OUTPUT_ENABLE = re.compile(r"PowerAPI::start\(|PowerAPI::connectDriver|"
                           r"PwmHAL::startDualOutput|PwmHAL::startSingleOutput|"
                           r"\bhrtim_out_en")
ALLOWED_MGMT = {("image", "list"), ("image", "upload"), ("image", "test"),
                ("reset",)}


class Refuse(Exception):
    pass


def utc_now():
    return datetime.datetime.now(datetime.timezone.utc).isoformat()


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 16), b""):
            digest.update(block)
    return digest.hexdigest()


def mcuboot_digest(path):
    data = pathlib.Path(path).read_bytes()
    magic, _load, hdr_size, prot_size, img_size, _flags = struct.unpack_from(
        "<IIHHII", data, 0)
    if magic != 0x96F3B83D:
        raise Refuse("not an MCUboot image")
    hashed_end = hdr_size + img_size + prot_size
    tlv_magic, tlv_total = struct.unpack_from("<HH", data, hashed_end)
    if tlv_magic != 0x6907:
        raise Refuse("unexpected TLV magic")
    computed = hashlib.sha256(data[:hashed_end]).hexdigest()
    position, end, stored = hashed_end + 4, hashed_end + tlv_total, None
    while position < end:
        tlv_type, tlv_len = struct.unpack_from("<HH", data, position)
        position += 4
        if tlv_type == 0x10:
            stored = data[position:position + tlv_len].hex()
        position += tlv_len
    if stored != computed:
        raise Refuse("embedded digest does not match the image content")
    return computed, len(data)


def verify_image(board_name, environment):
    board = BOARDS[board_name]
    directory = ROOT / "build_logs" / environment
    image = directory / "firmware.mcuboot.bin"
    elf = directory / "firmware.elf"
    if not image.is_file():
        raise Refuse("image not found: %s" % image)
    evidence = {"board": board_name, "environment": environment,
                "image": str(image)}

    ini = (ROOT / "platformio.ini").read_text()
    section = re.search(r"(?ms)^\[env:%s\][^\n]*\n(.*?)(?=^\[|\Z)"
                        % re.escape(environment), ini)
    if not section:
        raise Refuse("environment not in platformio.ini")
    module = re.search(r"-DMMC_MODULE_ID=(\d+)", section.group(1))
    if not module or int(module.group(1)) != board["module_id"]:
        raise Refuse("environment %s is not built for %s" % (environment, board_name))
    if "-DMMC_POWER_STAGE_ENABLE=1" in section.group(1):
        raise Refuse("power-stage environments are not accepted by this tool")
    evidence["build_flags"] = " ".join(section.group(1).split())

    sums = {}
    for line in (directory / "SHA256SUMS.txt").read_text().splitlines():
        match = re.match(r"^([0-9a-f]{64})\s+(.+)$", line.strip())
        if match:
            sums[match.group(2)] = match.group(1)
    for name in ("firmware.mcuboot.bin", "firmware.elf", "effective.config"):
        if sums.get(name) != sha256_file(directory / name):
            raise Refuse("%s does not match SHA256SUMS.txt" % name)
    evidence["file_sha256"] = sums["firmware.mcuboot.bin"]

    digest, size = mcuboot_digest(image)
    evidence["embedded_digest"] = digest
    if size > SLOT_SIZE:
        raise Refuse("image larger than the slot")
    result = subprocess.run([sys.executable, str(IMGTOOL), "verify", "-k",
                             str(SIGNING_KEY), str(image)],
                            capture_output=True, text=True, timeout=120)
    text = result.stdout + result.stderr
    if result.returncode != 0 or "Image was correctly validated" not in text:
        raise Refuse("signature verification failed")
    evidence["signature"] = "imgtool verify passed"

    config = (directory / "effective.config").read_text()
    if "CONFIG_BOOTLOADER_MCUBOOT=y" not in config:
        raise Refuse("not an MCUboot application")
    if "CONFIG_SHIELD_TWIST_V1_4_2=y" not in config:
        raise Refuse("not built for TWIST V1.4.2")
    if "# CONFIG_OWNTECH_MCUBOOT_AUTO_CONFIRM is not set" not in config:
        raise Refuse("auto-confirm is not disabled")

    symbols = subprocess.run([str(NM), "-C", str(elf)], capture_output=True,
                             text=True, timeout=120).stdout
    disassembly = subprocess.run([str(OBJDUMP), "-d", "-C", str(elf)],
                                 capture_output=True, text=True,
                                 timeout=300).stdout
    if CONFIRM.search(symbols) or CONFIRM.search(disassembly):
        raise Refuse("image contains MCUboot confirmation code")
    if OUTPUT_ENABLE.search(symbols) or OUTPUT_ENABLE.search(disassembly):
        raise Refuse("image contains power-output enable code")
    evidence["power_outputs"] = ("no PowerAPI::start, connectDriver, "
                                 "PwmHAL::start*Output or hrtim_out_en in the ELF")
    roles = set(re.findall(r"SyncCommunication::(initMaster|initSlave)", symbols))
    if roles != {board["sync_init"]}:
        raise Refuse("role mismatch: %s" % sorted(roles))
    evidence["role"] = board["sync_init"]
    # The expected UID word must be embedded in the image (UID check).
    uid = bytes.fromhex(board["uid_word0"])[::-1]
    if uid not in (directory / "firmware.bin").read_bytes():
        raise Refuse("board UID constant not found in the image")
    evidence["uid_check"] = "UID word 0x%s present in the image" % board["uid_word0"]
    return evidence


def resolve_port(board_name):
    from serial.tools import list_ports
    ports = list(list_ports.comports())
    mine = [p for p in ports if p.serial_number == BOARDS[board_name]["usb_serial"]]
    if len(mine) != 1:
        raise Refuse("%s: expected one port with serial %s, found %d"
                     % (board_name, BOARDS[board_name]["usb_serial"], len(mine)))
    if USB_VID_PID not in mine[0].hwid.upper():
        raise Refuse("unexpected VID:PID: %s" % mine[0].hwid)
    return {"device": mine[0].device, "usb_serial": mine[0].serial_number,
            "hwid": mine[0].hwid}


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
    def __init__(self, board_name, mcumgr, out):
        self.board_name, self.board = board_name, BOARDS[board_name]
        self.mcumgr, self.out = mcumgr, out

    def log(self, event, **fields):
        record = {"utc": utc_now(), "board": self.board_name, "event": event}
        record.update(fields)
        with (self.out / "events.jsonl").open("a") as handle:
            handle.write(json.dumps(record) + "\n")
        print(json.dumps(record))

    def mgmt(self, *command, timeout=60):
        if tuple(command[:2]) not in ALLOWED_MGMT and tuple(command[:1]) not in ALLOWED_MGMT:
            raise Refuse("MCUmgr command not permitted: %s" % " ".join(command))
        port = resolve_port(self.board_name)
        connstring = "dev=%s,baud=115200,mtu=128" % port["device"]
        return subprocess.run([str(self.mcumgr), "--conntype", "serial",
                               "--connstring", connstring, *command],
                              capture_output=True, text=True, timeout=timeout)

    def slots(self, label):
        result = self.mgmt("image", "list")
        text = result.stdout + result.stderr
        (self.out / ("slots_%s.txt" % label)).write_text(text)
        if result.returncode != 0:
            raise Refuse("image list failed (%s)" % label)
        slots = parse_image_list(result.stdout)
        self.log("image_list", label=label, slots=slots)
        return slots

    def check_slot0(self, slots):
        slot0 = slots.get(0)
        if slot0 is None or slot0["bootable"] is not True:
            raise Refuse("slot 0 missing or not bootable")
        if set(slot0["flags"]) != {"active", "confirmed"}:
            raise Refuse("slot 0 flags are %s" % slot0["flags"])
        if slot0["hash"] != self.board["original_digest"]:
            raise Refuse("slot 0 is not the preserved original of %s (hash %s)"
                         % (self.board_name, slot0["hash"]))

    def wait_port(self, seconds):
        deadline = time.monotonic() + seconds
        while True:
            try:
                return resolve_port(self.board_name)
            except Refuse:
                if time.monotonic() > deadline:
                    raise Refuse("board did not re-enumerate")
                time.sleep(0.25)

    def enter_bootloader(self):
        import serial
        port = resolve_port(self.board_name)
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

    def run(self, evidence):
        digest = evidence["embedded_digest"]
        self.enter_bootloader()
        before = self.slots("before_upload")
        self.check_slot0(before)
        slot1 = before.get(1)
        if slot1 is not None and slot1["flags"]:
            raise Refuse("slot 1 has flags %s; refusing to overwrite" % slot1["flags"])
        self.log("upload_start", slot1_previous=slot1, digest=digest)
        # Progress goes straight to a file so that a stalled upload leaves
        # evidence. A normal upload takes well under a minute.
        port = resolve_port(self.board_name)
        with (self.out / "upload.txt").open("w") as progress:
            process = subprocess.Popen(
                [str(self.mcumgr), "--conntype", "serial", "--connstring",
                 "dev=%s,baud=115200,mtu=128" % port["device"], "image",
                 "upload", evidence["image"]],
                stdout=progress, stderr=subprocess.STDOUT)
            try:
                returncode = process.wait(timeout=150)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
                raise Refuse("upload stalled for 150 s; stopped (see upload.txt)")
        if returncode != 0:
            raise Refuse("upload failed (exit %d)" % returncode)
        after = self.slots("after_upload")
        self.check_slot0(after)
        if after.get(1, {}).get("hash") != digest:
            raise Refuse("slot 1 does not hold the uploaded image")
        result = self.mgmt("image", "test", digest)
        (self.out / "test_mark.txt").write_text(result.stdout + result.stderr)
        if result.returncode != 0:
            raise Refuse("image test failed")
        marked = self.slots("after_test_mark")
        self.check_slot0(marked)
        if marked.get(1, {}).get("flags") != ["pending"]:
            raise Refuse("slot 1 flags are %s, expected exactly pending"
                         % marked.get(1, {}).get("flags"))
        result = self.mgmt("reset")
        (self.out / "reset.txt").write_text(result.stdout + result.stderr)
        self.log("reset_requested", returncode=result.returncode,
                 note="MCUboot boots the test image once; the next restart "
                      "returns to the original firmware")
        time.sleep(3.0)
        self.log("after_reset", **self.wait_port(30))


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--board", choices=sorted(BOARDS), required=True)
    parser.add_argument("--environment", required=True)
    parser.add_argument("--mcumgr", type=pathlib.Path, required=False)
    parser.add_argument("--execute", action="store_true")
    parser.add_argument("--approval-ref", default="")
    args = parser.parse_args()

    stamp = datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    mode = "execute" if args.execute else "dryrun"
    out = (ROOT / "validation_results" / "hardware"
           / ("%s_flash_%s_%s_%s" % (stamp, args.board.lower(), args.environment, mode)))
    out.mkdir(parents=True, exist_ok=False)
    session = Session(args.board, args.mcumgr, out)
    status = "completed"
    try:
        evidence = verify_image(args.board, args.environment)
        (out / "image_verification.json").write_text(json.dumps(evidence, indent=2))
        session.log("image_verified", **evidence)
        session.log("usb_enumeration", **resolve_port(args.board))
        if not args.execute:
            session.log("dry_run_complete", note="no port opened")
        else:
            if not args.approval_ref:
                raise Refuse("--approval-ref is required with --execute")
            if not args.mcumgr or not args.mcumgr.is_file():
                raise Refuse("--mcumgr <path to mcumgr.exe> is required")
            session.log("authorized", approval_ref=args.approval_ref,
                        mcumgr_sha256=sha256_file(args.mcumgr))
            session.run(evidence)
    except Refuse as exc:
        status = "refused"
        session.log("STOP", reason=str(exc))
    except Exception as exc:  # unexpected: stop, never retry
        status = "error"
        session.log("STOP", reason="unexpected error: %r" % (exc,))
    (out / "summary.json").write_text(json.dumps(
        {"utc": utc_now(), "status": status, "mode": mode, "board": args.board,
         "environment": args.environment}, indent=2))
    print("Evidence:", out)
    sys.exit(0 if status == "completed" else 2)


if __name__ == "__main__":
    main()
