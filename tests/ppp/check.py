"""Check PPP selection in the resolved PlatformIO config and optional build artifacts."""

import argparse
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.dont_write_bytecode = True
import product

PATCH = "symlink://lib_extra/PPP"
ADAPTER = ("network/ppp", "network/ppp_link")  # The only units that see the vendor type.
CLIENTS = ("aprs/telemetry", "network/events", "network/wifi", "web/api", "web/api_about")


def check_config():
    if (ROOT / "lib/PPP").exists():
        raise SystemExit("lib/PPP shadows the framework's PPP library")
    raw = subprocess.check_output(["pio", "project", "config", "--json-output"], cwd=ROOT)
    catalog = product.load_catalog(ROOT / "product/catalog.toml")
    targets = {}
    for section, items in json.loads(raw):
        if not section.startswith("env:"):
            continue
        name = section[4:]
        env = dict(items)
        # A platform that the catalog does not know stops here: check the PPP API and
        # the teardown order before adding it.
        try:
            plan = product.plan_of(catalog, name, product.options_from(lambda key: env.get(key, ""), env))
        except product.ProductError as error:
            raise SystemExit(str(error))
        enabled = plan.has("ppp")
        legacy = "/53.03.13/" in env["platform"]
        if (PATCH in plan.libs) != (enabled and legacy) or PATCH in env.get("lib_deps", []):
            raise SystemExit(f"{name}: only the plan of PPP on Arduino 3.1.3 should use {PATCH}")
        targets[name] = ("lib_extra/PPP" if legacy else "libraries/PPP") if enabled else None
    if not any(targets.values()):
        raise SystemExit("No PPP targets found")
    print(f"Checked {len(targets)} environments, {sum(map(bool, targets.values()))} with PPP")
    return targets


def check_build(folder, expected):
    # PlatformIO can discover PPP even when the C++ preprocessor excludes it.
    # Inspect the compiler dependencies and the linked application instead.
    if not (folder / "firmware.elf").is_file():
        raise SystemExit(f"Build {folder.name} first (missing firmware.elf in {folder})")
    for unit in ADAPTER + CLIENTS:
        path = folder / "src" / f"{unit}.cpp.d"
        # The adapter is left out of a build without PPP, so it has no dependencies.
        if not expected and unit in ADAPTER and not path.is_file():
            continue
        dep = path.read_text().replace("\\", "/")
        if expected and unit in ADAPTER:
            if f"{expected}/src/PPP.h" not in dep:
                raise SystemExit(f"{folder.name}: {unit}.cpp did not use {expected}")
        elif "/PPP/src/PPP.h" in dep:
            raise SystemExit(f"{folder.name}: unexpected PPP header in {unit}.cpp")
    if expected:
        sources = list(folder.glob("lib*/PPP/PPP.cpp.d"))
        if len(sources) != 1 or f"{expected}/src/PPP.cpp" not in sources[0].read_text().replace("\\", "/"):
            raise SystemExit(f"{folder.name}: expected one PPP implementation from {expected}")
    with (folder / "firmware.map").open(errors="replace") as linker_map:
        # Look for an address, not a section listed under discarded input.
        # The RISC-V map demangles names, while Xtensa keeps the ABI spelling.
        linked = any(
            line.lstrip().startswith("0x")
            and ("PPPClass::begin(" in line or "_ZN8PPPClass5beginE" in line)
            for line in linker_map
        )
    if linked != bool(expected):
        raise SystemExit(f"{folder.name}: unexpected PPP link result")
    print(f"{folder.name}: {expected or 'PPP disabled'} OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("environments", nargs="*", help="Already built environments to check")
    parser.add_argument("--build-dir", type=Path, default=ROOT / ".pio/build")
    args = parser.parse_args()
    targets = check_config()
    for name in args.environments:
        if name not in targets:
            parser.error(f"Unknown environment: {name}")
        check_build(args.build_dir / name, targets[name])
