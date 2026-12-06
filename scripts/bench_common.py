"""Shared helpers of the ten-board tools (bench_register.py, bench_build.py,
bench_flash.py). See MMC_10_BOARDS_CONSENSUS.md.

Single source of truth for the boards: include/boards.hpp. The tools read the
registry from that file; nothing about a board is stored anywhere else.

No hardware access happens when this module is imported.
"""
import hashlib
import math
import os
import pathlib
import re
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
BOARDS_HPP = ROOT / "include" / "boards.hpp"
PLATFORMIO_INI = ROOT / "platformio.ini"
BUILD_LOGS = ROOT / "build_logs"
BENCH_DIR = ROOT / "bench"

USB_VID_PID = "2FE3:0100"
SLOT_SIZE = 0x37800
MODULES = range(1, 11)

# stage -> (uses the power stage, Consensus balancing enabled, description)
STAGES = {
    "consensus": (True, True,
                  "power stage, open-loop reference, Consensus balancing ON"),
}

CONFIRM = re.compile(r"_img_validation|boot_write_img_confirmed|"
                     r"boot_set_confirmed|boot_is_img_confirmed")
GATE_START = re.compile(r"PowerAPI::start\(")

_LINE = re.compile(
    r"^(?P<indent>\s*)/\* SM(?P<module>\d+)\s*\*/ \{(?P<uid>0|0x[0-9A-Fa-f]{8}UL), "
    r"\{(?P<cal>[^{}]*)\}\},\s*$")


class BenchError(Exception):
    """A check failed: the tool stops and changes nothing further."""


# ---- board registry (include/boards.hpp) -----------------------------------

def _parse_float(token):
    token = token.strip()
    if not re.fullmatch(r"[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?f", token):
        raise BenchError("unexpected calibration value in boards.hpp: %r" % token)
    return float(token[:-1])


def read_registry(path=BOARDS_HPP):
    """Return {module: {"uid": int, "calibration": dict or None}} for 1..10."""
    registry = {}
    for line in pathlib.Path(path).read_text().splitlines():
        match = _LINE.match(line)
        if not match:
            continue
        module = int(match.group("module"))
        uid = int(match.group("uid").rstrip("UL"), 16) if match.group("uid") != "0" else 0
        cal_text = match.group("cal").strip()
        calibration = None
        if cal_text:
            parts = [p.strip() for p in cal_text.split(",")]
            if len(parts) != 5 or parts[0] not in ("true", "false"):
                raise BenchError("unexpected calibration record for SM%d" % module)
            calibration = {
                "established": parts[0] == "true",
                "v_high_gain": _parse_float(parts[1]),
                "v_high_offset": _parse_float(parts[2]),
                "i2_low_gain": _parse_float(parts[3]),
                "i2_low_offset": _parse_float(parts[4]),
            }
        registry[module] = {"uid": uid, "calibration": calibration}
    if sorted(registry) != list(MODULES):
        raise BenchError("include/boards.hpp: expected one registry line for each "
                         "of SM1..SM10, found %s" % sorted(registry))
    return registry


def calibration_valid(calibration):
    """Same rule as boards::calibration_valid in include/boards.hpp."""
    if not calibration or not calibration["established"]:
        return False
    values = [calibration[k] for k in ("v_high_gain", "v_high_offset",
                                       "i2_low_gain", "i2_low_offset")]
    return (all(math.isfinite(v) for v in values)
            and calibration["v_high_gain"] > 0.0
            and calibration["i2_low_gain"] != 0.0)


def c_float(value):
    """A float literal that survives the round trip through a C++ float."""
    if not math.isfinite(value):
        raise BenchError("calibration values must be finite")
    text = "%.9g" % value
    if "." not in text and "e" not in text:
        text += ".0"
    return text + "f"


def format_line(module, uid, calibration, indent="    "):
    uid_text = "0" if uid == 0 else "0x%08XUL" % uid
    if calibration:
        cal_text = "%s, %s, %s, %s, %s" % (
            "true" if calibration["established"] else "false",
            c_float(calibration["v_high_gain"]), c_float(calibration["v_high_offset"]),
            c_float(calibration["i2_low_gain"]), c_float(calibration["i2_low_offset"]))
    else:
        cal_text = ""
    label = ("/* SM%d" % module).ljust(8) + "*/"
    return "%s%s {%s, {%s}}," % (indent, label, uid_text, cal_text)


def write_registry_line(module, uid, calibration, path=BOARDS_HPP):
    """Rewrite the single line of one module; every other byte is kept."""
    path = pathlib.Path(path)
    raw = path.read_bytes()
    newline = "\r\n" if b"\r\n" in raw else "\n"
    lines = raw.decode("utf-8").split(newline)
    hits = [n for n, line in enumerate(lines)
            if _LINE.match(line) and int(_LINE.match(line).group("module")) == module]
    if len(hits) != 1:
        raise BenchError("registry line of SM%d not found exactly once" % module)
    indent = _LINE.match(lines[hits[0]]).group("indent")
    lines[hits[0]] = format_line(module, uid, calibration, indent)
    path.write_bytes(newline.join(lines).encode("utf-8"))
    check = read_registry(path)[module]
    if check["uid"] != uid:
        raise BenchError("verification after writing boards.hpp failed")


# ---- USB ---------------------------------------------------------------------

def uid_from_usb_serial(serial_number):
    """First word of the STM32 unique ID from the USB serial number.

    The OwnTech firmware reports UID word 1 followed by word 0 (checked on the
    two boards of the V4 session: serial 423250070032002C <-> UID
    0032002C-42325007-...). The firmware itself re-checks the UID at start-up
    and halts on a mismatch, so a wrong derivation cannot go unnoticed.
    """
    text = (serial_number or "").strip()
    if not re.fullmatch(r"[0-9A-Fa-f]{16}", text):
        raise BenchError("unexpected USB serial number %r (16 hex digits expected)"
                         % serial_number)
    return int(text[8:], 16)


def connected_boards():
    """[(usb_serial, device, hwid)] of the OwnTech boards visible on USB."""
    try:
        from serial.tools import list_ports
    except ImportError:
        raise BenchError("pyserial is missing: run this tool with the PlatformIO "
                         "Python (it ships pyserial) or `pip install pyserial`")
    found = []
    for port in list_ports.comports():
        if USB_VID_PID in (port.hwid or "").upper() and port.serial_number:
            found.append((port.serial_number.upper(), port.device, port.hwid))
    return found


def port_of_uid(uid):
    """The single connected board whose USB serial number carries this UID."""
    suffix = "%08X" % uid
    mine = [b for b in connected_boards() if b[0].endswith(suffix)]
    if len(mine) != 1:
        raise BenchError("expected exactly one connected board with UID %s, found %d"
                         % (suffix, len(mine)))
    return mine[0]


# ---- environments ------------------------------------------------------------

def env_name(stage, module):
    if stage not in STAGES:
        raise BenchError("unknown stage %r (choose %s)" % (stage, ", ".join(STAGES)))
    if module not in MODULES:
        raise BenchError("module must be 1..10")
    return "bench_%s_sm%d" % (stage, module)


def env_flags(environment):
    ini = PLATFORMIO_INI.read_text()
    section = re.search(r"(?ms)^\[env:%s\][^\n]*\n(.*?)(?=^\[|\Z)"
                        % re.escape(environment), ini)
    if not section:
        raise BenchError("environment %s is not in platformio.ini" % environment)
    return " ".join(section.group(1).split())


def check_env_flags(stage, module):
    """The environment must carry exactly the flags its name promises."""
    power, balance, _ = STAGES[stage]
    flags = env_flags(env_name(stage, module))
    expected = {
        "-DMMC_DEPLOYMENT=2": True,
        "-DMMC_MODULE_ID=%d " % module: True,
        "-DMMC_POWER_STAGE_ENABLE=1": power,
        "-DMMC_BALANCE_ENABLED=0": not balance,
        "-DMMC_UID_CHECK=0": False,
        "-DMMC_DIAG_ARM_CURRENT_MA": False,
    }
    for flag, wanted in expected.items():
        if (flag in flags + " ") != wanted:
            raise BenchError("%s: flag %s %s" % (env_name(stage, module), flag.strip(),
                                                 "missing" if wanted else "must not be set"))
    return flags


def parse_modules(text):
    """'1-10', '3', '1,2,6-8' -> sorted list of module ids."""
    modules = set()
    for part in text.split(","):
        part = part.strip()
        if not part:
            continue
        if "-" in part:
            first, last = part.split("-", 1)
            modules.update(range(int(first), int(last) + 1))
        else:
            modules.add(int(part))
    if not modules or not modules <= set(MODULES):
        raise BenchError("modules must be within 1..10")
    return sorted(modules)


# ---- PlatformIO tools --------------------------------------------------------

def pio_home():
    return pathlib.Path(os.environ.get("PLATFORMIO_CORE_DIR",
                                       pathlib.Path.home() / ".platformio"))


def _exe(name):
    return name + (".exe" if os.name == "nt" else "")


def tool_nm():
    if os.environ.get("MMC_BENCH_NM"):  # any nm that reads ARM ELF files
        return pathlib.Path(os.environ["MMC_BENCH_NM"])
    return pio_home() / "packages" / "toolchain-gccarmnoneeabi" / "bin" / _exe("arm-none-eabi-nm")


def tool_imgtool():
    return (pio_home() / "packages" / "framework-zephyr" / "_pio" / "bootloader"
            / "mcuboot" / "scripts" / "imgtool.py")


def tool_signing_key():
    return (pio_home() / "packages" / "framework-zephyr" / "_pio" / "bootloader"
            / "mcuboot" / "root-rsa-2048.pem")


def tool_pio():
    candidates = [pio_home() / "penv" / ("Scripts" if os.name == "nt" else "bin") / _exe("pio")]
    for candidate in candidates:
        if candidate.is_file():
            return str(candidate)
    import shutil
    found = shutil.which("pio") or shutil.which("platformio")
    if not found:
        raise BenchError("PlatformIO (pio) not found")
    return found


# ---- image checks ------------------------------------------------------------

def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 16), b""):
            digest.update(block)
    return digest.hexdigest()


def mcuboot_digest(path):
    """Digest stored in the MCUboot image, checked against its content."""
    data = pathlib.Path(path).read_bytes()
    magic, _load, hdr_size, prot_size, img_size, _flags = struct.unpack_from(
        "<IIHHII", data, 0)
    if magic != 0x96F3B83D:
        raise BenchError("not an MCUboot image: %s" % path)
    hashed_end = hdr_size + img_size + prot_size
    tlv_magic, tlv_total = struct.unpack_from("<HH", data, hashed_end)
    if tlv_magic != 0x6907:
        raise BenchError("unexpected TLV magic")
    computed = hashlib.sha256(data[:hashed_end]).hexdigest()
    position, end, stored = hashed_end + 4, hashed_end + tlv_total, None
    while position < end:
        tlv_type, tlv_len = struct.unpack_from("<HH", data, position)
        position += 4
        if tlv_type == 0x10:
            stored = data[position:position + tlv_len].hex()
        position += tlv_len
    if stored != computed:
        raise BenchError("embedded digest does not match the image content")
    return computed, len(data)


def list_symbols(elf, nm=None):
    nm = pathlib.Path(nm) if nm else tool_nm()
    if not nm.is_file():
        raise BenchError("arm-none-eabi-nm not found (%s); build once with "
                         "PlatformIO so that the toolchain is installed" % nm)
    result = subprocess.run([str(nm), "-C", str(elf)], capture_output=True,
                            text=True, timeout=120)
    if result.returncode != 0 or not result.stdout:
        raise BenchError("could not list the symbols of %s" % elf)
    return result.stdout


def verify_image(stage, module, registry=None, directory=None, nm=None,
                 check_signature=True, check_sums=False):
    """Offline checks of one bench image. Returns a dict of evidence.

    Raises BenchError when the image is not exactly what its environment
    name promises: right board (UID constant), right role, no MCUboot
    self-confirmation, and gate-start code present if and only if the stage
    uses the power stage AND the board holds a valid calibration.
    """
    registry = registry or read_registry()
    environment = env_name(stage, module)
    directory = pathlib.Path(directory) if directory else BUILD_LOGS / environment
    power, balance, _ = STAGES[stage]
    board = registry[module]
    image = directory / "firmware.mcuboot.bin"
    elf = directory / "firmware.elf"
    binary = directory / "firmware.bin"
    config_file = directory / "effective.config"
    for path in (image, elf, binary, config_file):
        if not path.is_file():
            raise BenchError("missing %s: run scripts/bench_build.py first" % path)
    if board["uid"] == 0:
        raise BenchError("SM%d has no registered board (scripts/bench_register.py uid)"
                         % module)
    evidence = {"environment": environment, "module": module, "stage": stage,
                "image": str(image), "build_flags": check_env_flags(stage, module),
                "uid_word0": "%08x" % board["uid"]}

    if check_sums:
        sums = {}
        sums_file = directory / "SHA256SUMS.txt"
        if not sums_file.is_file():
            raise BenchError("missing %s: run scripts/bench_build.py first" % sums_file)
        for line in sums_file.read_text().splitlines():
            match = re.match(r"^([0-9a-f]{64})\s+(.+)$", line.strip())
            if match:
                sums[match.group(2)] = match.group(1)
        for name in ("firmware.mcuboot.bin", "firmware.elf", "firmware.bin",
                     "effective.config"):
            if sums.get(name) != sha256_file(directory / name):
                raise BenchError("%s does not match SHA256SUMS.txt: rebuild" % name)

    digest, size = mcuboot_digest(image)
    evidence["embedded_digest"] = digest
    evidence["file_sha256"] = sha256_file(image)
    if size > SLOT_SIZE:
        raise BenchError("image larger than the MCUboot slot")

    if check_signature:
        imgtool, key = tool_imgtool(), tool_signing_key()
        if not imgtool.is_file() or not key.is_file():
            raise BenchError("imgtool or signing key not found in the PlatformIO "
                             "packages (%s)" % imgtool)
        result = subprocess.run([sys.executable, str(imgtool), "verify", "-k",
                                 str(key), str(image)],
                                capture_output=True, text=True, timeout=120)
        if (result.returncode != 0
                or "Image was correctly validated" not in result.stdout + result.stderr):
            raise BenchError("MCUboot signature verification failed")
        evidence["signature"] = "imgtool verify passed"

    config = config_file.read_text()
    if "CONFIG_BOOTLOADER_MCUBOOT=y" not in config:
        raise BenchError("not an MCUboot application")
    if "CONFIG_SHIELD_TWIST_V1_4_2=y" not in config:
        raise BenchError("not built for TWIST V1.4.2")
    if "CONFIG_OWNTECH_MCUBOOT_AUTO_CONFIRM=y" in config:
        raise BenchError("MCUboot auto-confirmation is enabled")

    symbols = list_symbols(elf, nm)
    if CONFIRM.search(symbols):
        raise BenchError("image contains MCUboot confirmation code")
    roles = set(re.findall(r"SyncCommunication::(initMaster|initSlave)", symbols))
    wanted_role = "initMaster" if module == 1 else "initSlave"
    if roles != {wanted_role}:
        raise BenchError("role mismatch: %s linked, %s expected"
                         % (sorted(roles), wanted_role))
    evidence["role"] = "Master" if module == 1 else "Follower"
    for needed in (r"\btanhf\b", r"mmc::protection::trip", r"PowerAPI::stop\("):
        if not re.search(needed, symbols):
            raise BenchError("expected code missing from the image: %s" % needed)

    gate_start = bool(GATE_START.search(symbols))
    if power:
        if not calibration_valid(board["calibration"]):
            raise BenchError(
                "SM%d has no established calibration: a %s image of this board is "
                "built with the power stage LOCKED and cannot run the test "
                "(scripts/bench_register.py calibration)" % (module, stage))
        if not gate_start:
            raise BenchError("power stage requested but gate-start code is absent: "
                             "the image was built before the calibration was "
                             "entered; rebuild")
        evidence["power_stage"] = "UNLOCKED (gate-start code present)"
    else:
        if gate_start:
            raise BenchError("an image without the power stage must not contain "
                             "gate-start code")
        evidence["power_stage"] = "absent (no gate-start code)"
    evidence["balancing"] = "Consensus ON" if balance else "OFF (PS-PWM only)"

    uid_bytes = struct.pack("<I", board["uid"])
    if uid_bytes not in binary.read_bytes():
        raise BenchError("board UID constant not found in the image: rebuild after "
                         "editing include/boards.hpp")
    return evidence
