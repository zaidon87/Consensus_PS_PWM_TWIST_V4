"""Build and verify the ten Consensus images (MMC_10_BOARDS_CONSENSUS.md).

  python scripts/bench_build.py --stage consensus
  python scripts/bench_build.py --stage consensus --modules 1-10
  python scripts/bench_build.py --stage consensus --build-dir C:\\MMC_bench
  python scripts/bench_build.py --stage consensus --verify-only

One configuration: power stage, neighbour Consensus balancing ON, outer loop
open (fixed 50 Hz sine from SM1). The argument --stage consensus is kept so
that the command lines stay the same.

BUILD ONLY: nothing is uploaded and no serial port is opened. For every board
the tool refuses to continue unless
  - the board is registered in include/boards.hpp (UID),
  - the board holds an established calibration,
  - the built image carries that board's UID, the right role, no MCUboot
    self-confirmation, and gate-start code exactly when the stage needs it.
Results: build_logs/bench_consensus_sm<k>/ (binaries, effective.config,
build-info.json, SHA256SUMS.txt). Works on Windows and Linux; run it with the
PlatformIO Python.
"""
import argparse
import json
import os
import pathlib
import shutil
import subprocess
import sys

import bench_common as bc

ARTIFACTS = ("firmware.bin", "firmware.elf", "firmware.mcuboot.bin")


def default_build_dir():
    # Short and without spaces: the Zephyr/CMake reply file names exceed the
    # Windows path limit otherwise (same reason as scripts/build.ps1).
    if os.name == "nt":
        return pathlib.Path("C:/MMC_V4_bench_build")
    return pathlib.Path.home() / "mmc_v4_bench_build"


def preflight(stage, modules, registry):
    power = bc.STAGES[stage][0]
    problems = []
    for module in modules:
        record = registry[module]
        if record["uid"] == 0:
            problems.append("SM%d: no board registered (bench_register.py uid)" % module)
        elif power and not bc.calibration_valid(record["calibration"]):
            problems.append("SM%d: no established calibration "
                            "(bench_register.py calibration)" % module)
        try:
            bc.check_env_flags(stage, module)
        except bc.BenchError as exc:
            problems.append(str(exc))
    if problems:
        raise bc.BenchError("cannot build stage %s:\n  " % stage + "\n  ".join(problems))


def build(environments, build_dir, log_path):
    if " " in str(build_dir):
        raise bc.BenchError("the build directory must not contain spaces: %s" % build_dir)
    build_dir.mkdir(parents=True, exist_ok=True)
    command = [bc.tool_pio(), "run", "-d", str(bc.ROOT)]
    for environment in environments:
        command += ["-e", environment]
    env = dict(os.environ, PLATFORMIO_BUILD_DIR=str(build_dir))
    print("Building %d environment(s); log: %s" % (len(environments), log_path))
    with open(log_path, "w") as log:
        result = subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT)
    if result.returncode != 0:
        tail = pathlib.Path(log_path).read_text(errors="replace").splitlines()[-25:]
        raise bc.BenchError("build failed (see %s):\n%s" % (log_path, "\n".join(tail)))


def collect(environment, build_dir):
    source = build_dir / environment
    dest = bc.BUILD_LOGS / environment
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    for name in ARTIFACTS:
        if not (source / name).is_file():
            raise bc.BenchError("%s: %s was not produced" % (environment, name))
        shutil.copy2(source / name, dest / name)
    shutil.copy2(source / "zephyr" / ".config", dest / "effective.config")
    return dest


def write_records(dest, evidence):
    (dest / "build-info.json").write_text(json.dumps(evidence, indent=2) + "\n")
    lines = []
    for path in sorted(p for p in dest.iterdir() if p.is_file() and p.name != "SHA256SUMS.txt"):
        lines.append("%s  %s" % (bc.sha256_file(path), path.name))
    (dest / "SHA256SUMS.txt").write_text("\n".join(lines) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--stage", choices=sorted(bc.STAGES), required=True)
    parser.add_argument("--modules", default="1-10")
    parser.add_argument("--build-dir", type=pathlib.Path, default=default_build_dir())
    parser.add_argument("--verify-only", action="store_true",
                        help="re-check the images already in build_logs/")
    args = parser.parse_args()
    try:
        modules = bc.parse_modules(args.modules)
        registry = bc.read_registry()
        preflight(args.stage, modules, registry)
        environments = [bc.env_name(args.stage, m) for m in modules]
        if not args.verify_only:
            bc.BUILD_LOGS.mkdir(exist_ok=True)
            build(environments, args.build_dir,
                  bc.BUILD_LOGS / ("bench_build_%s.log" % args.stage))
        rows = []
        for module, environment in zip(modules, environments):
            if args.verify_only:
                dest = bc.BUILD_LOGS / environment
                evidence = bc.verify_image(args.stage, module, registry, dest,
                                           check_sums=True)
            else:
                dest = collect(environment, args.build_dir)
                evidence = bc.verify_image(args.stage, module, registry, dest)
                write_records(dest, evidence)
            rows.append(evidence)
        print("\nenvironment              role      UID word0  power stage"
              "                          balancing          image digest")
        for e in rows:
            print("%-24s %-9s %s   %-36s %-18s %s..."
                  % (e["environment"], e["role"], e["uid_word0"], e["power_stage"],
                     e["balancing"], e["embedded_digest"][:16]))
        print("\nStage %s: %d image(s) verified. Nothing was uploaded."
              % (args.stage, len(rows)))
    except bc.BenchError as exc:
        sys.exit("STOP: %s" % exc)


if __name__ == "__main__":
    main()
