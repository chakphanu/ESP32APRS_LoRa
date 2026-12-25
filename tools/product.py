"""Resolve what a firmware is made of: product/catalog.toml, a board profile and the
custom_ options of an env give one plan. tools/build_parts.py gives it to PlatformIO.

    python3 tools/product.py explain ENV [-c INI]
    python3 tools/product.py generate ENV DIR [-c INI]

Nothing here needs PlatformIO, so that a host test can run all of it.
"""
import sys

# Before tomllib, so that an older Python says what it lacks and not where it failed.
if sys.version_info < (3, 11):
    sys.exit("Error: the firmware build needs Python 3.11 or newer for tomllib, but %s is %d.%d"
             % (sys.executable, sys.version_info[0], sys.version_info[1]))

import argparse
import configparser
import dataclasses
import difflib
import pathlib
import re
import shlex
import tomllib

import product_sensors

ROOT = pathlib.Path(__file__).resolve().parents[1]
# What a product reads of an env.
OPTIONS = ("custom_board", "custom_features", "custom_sensors", "custom_firmware_name", "custom_shipping",
           "platform", "build_flags", "build_src_flags")

KINDS = ("base", "feature", "role", "driver", "sensor")
# Macros that a build_flags once set and that a board profile owns now.
MOVED_TO_PROFILE = {"STRIP_PIN": "pixels and FW_HAS_PIXELS", "PCF85063": "FW_HAS_PCF85063"}
ADDRESSES = ("i2c", "fixed", "probed", "channel", "pin", "unit", "register", "unused")
LISTS = ("requires", "conflicts", "provides", "sources", "lib_dirs", "lib_ignore", "defines",
         "off_defines", "ports", "wraps")
TEXTS = ("kind", "board", "address", "header", "symbol")
SWITCHES = ("board_only", "default")
# The addresses that a new row can get, by the kinds where the row chooses one.
USUAL_ADDRESSES = {"i2c": (0x08, 0x77), "channel": (0, 3), "pin": (0, 63), "unit": (1, 255),
                   "register": (1000, 65535)}
# The points of setup() and loop() in src/main.cpp that parts fill, in the order of their call.
STAGES = ("startStorage", "restoreClock", "serviceScreen", "serviceStorage")
# Sensors of a product that names none.
ALL = ("all",)


class CatalogError(Exception):
    """The catalog contradicts itself or the project."""


class ProductError(Exception):
    """A product that cannot be built. The text names the env and how a part came in."""


@dataclasses.dataclass(frozen=True)
class Lib:
    spec: str
    framework: str = ""  # Empty: every framework


@dataclasses.dataclass(frozen=True)
class Part:
    id: str
    kind: str
    requires: tuple = ()
    conflicts: tuple = ()
    provides: tuple = ()
    sources: tuple = ()
    libs: tuple = ()
    lib_dirs: tuple = ()
    lib_ignore: tuple = ()
    defines: tuple = ()
    off_defines: tuple = ()
    board: str = ""
    board_only: bool = False
    default: bool = False
    ports: tuple = ()
    wraps: tuple = ()  # Functions that the linker wraps
    address: str = ""
    usual_address: int = 0
    header: str = ""
    symbol: str = ""
    hooks: tuple = ()  # (stage, function)


@dataclasses.dataclass(frozen=True)
class Catalog:
    parts: tuple  # In the order of the file, which every list of a plan follows.
    capabilities: tuple  # (name, "one" or "many")
    frameworks: tuple  # (name, text of the platform URL)
    unserved: tuple  # Ports without a driver

    def part(self, name):
        return next((part for part in self.parts if part.id == name), None)


@dataclasses.dataclass(frozen=True)
class Product:
    env: str
    board: str
    framework: str
    features: tuple = ()
    sensors: tuple = ALL
    firmware_name: str = ""
    shipping: bool = True


@dataclasses.dataclass(frozen=True)
class Hook:
    stage: str
    header: str
    symbol: str


@dataclasses.dataclass(frozen=True)
class Plan:
    env: str
    board: str
    framework: str
    firmware_name: str
    shipping: bool  # False: its binary is kept apart from those of a release.
    parts: tuple  # (id, chain), where the chain says why the part is in
    sources: tuple  # Those of the catalog that are built
    excluded: tuple  # Those of the catalog that are not
    libs: tuple
    lib_dirs: tuple
    lib_ignore: tuple  # With every library of the catalog that no part of the plan names
    other_links: tuple  # Libraries that are linked into libdeps for another framework only
    defines: tuple  # FW_BOARD and those of the parts
    hooks: tuple  # In the order of the catalog
    wraps: tuple = ()  # Of the linker

    def has(self, name):
        return any(part == name for part, _ in self.parts)


def _texts(where, value):
    if not isinstance(value, list) or not all(isinstance(item, str) for item in value):
        raise CatalogError(f"{where}: a list of texts is expected")
    return tuple(value)


def _lib(where, value, frameworks):
    if isinstance(value, str):
        return Lib(value)
    if not isinstance(value, dict) or set(value) != {"spec", "framework"}:
        raise CatalogError(f"{where}: a lib is a text, or {{ spec, framework }}")
    if value["framework"] not in frameworks:
        raise CatalogError(f"{where}: unknown framework {value['framework']}")
    return Lib(value["spec"], value["framework"])


def _part(name, table, frameworks):
    values = {}
    for key, value in table.items():
        where = f"part {name}, {key}"
        if key in LISTS:
            values[key] = _texts(where, value)
        elif key in TEXTS and isinstance(value, str):
            values[key] = value
        elif key in SWITCHES and isinstance(value, bool):
            values[key] = value
        elif key == "usual_address" and type(value) is int:
            values[key] = value
        elif key == "hooks" and isinstance(value, dict) and all(isinstance(item, str) for item in value.values()):
            values[key] = tuple(value.items())
        elif key == "libs" and isinstance(value, list):
            values[key] = tuple(_lib(where, item, frameworks) for item in value)
        else:
            raise CatalogError(f"{where}: unknown key or wrong type")
    part = Part(name, **{"kind": "", **values})
    if part.kind not in KINDS:
        raise CatalogError(f"part {name}: unknown kind '{part.kind}'")
    if part.kind == "sensor":
        if not part.ports or part.address not in ADDRESSES or not part.header or not part.symbol:
            raise CatalogError(f"part {name}: a sensor has ports, a known address, a header and a symbol")
    elif part.ports or part.address:
        raise CatalogError(f"part {name}: only a sensor has ports and an address")
    elif bool(part.header) != bool(part.hooks) or part.symbol:
        raise CatalogError(f"part {name}: hooks come with the header that declares them, without a symbol")
    for symbol in part.wraps:
        if not re.fullmatch(r"[A-Za-z_]\w*", symbol):
            raise CatalogError(f"part {name}: wraps {symbol!r} is no name of a function")
    if "usual_address" in values:
        low, high = USUAL_ADDRESSES.get(part.address, (1, 0))
        if not low <= part.usual_address <= high:
            raise CatalogError(f"part {name}: no usual address, or one out of the range of its kind")
    for stage, _ in part.hooks:
        if part.kind == "sensor" or stage not in STAGES:
            raise CatalogError(f"part {name}: no hook {stage}: {', '.join(STAGES)} of a part that is no sensor")
    if part.default and part.kind != "feature":
        raise CatalogError(f"part {name}: only a feature can be a default")
    if part.board_only and not part.board:
        raise CatalogError(f"part {name}: board_only without a board macro")
    if part.kind == "base" and part.board:
        raise CatalogError(f"part {name}: a base part is in every product")
    return part


def _overlap(a, b):
    return a == b or (a.endswith("/") and b.startswith(a)) or (b.endswith("/") and a.startswith(b))


def _single_owners(parts):
    owned = {"source": [], "define": [], "port": [], "wrap": []}
    for part in parts:
        owned["source"] += [(source, part.id) for source in part.sources]
        owned["define"] += [(define.split("=")[0], part.id) for define in part.defines + part.off_defines]
        owned["port"] += [(port, part.id) for port in part.ports]
        owned["wrap"] += [(symbol, part.id) for symbol in part.wraps]
    for what, items in owned.items():
        for index, (item, owner) in enumerate(items):
            for other, second in items[:index]:
                if _overlap(item, other) if what == "source" else item == other:
                    raise CatalogError(f"{what} {item} has two owners: {second} and {owner}")


def _no_cycles(catalog):
    done = set()

    def walk(name, path):
        if name in path:
            raise CatalogError("dependency cycle: " + " -> ".join(path[path.index(name):] + [name]))
        if name in done:
            return
        for need in catalog.part(name).requires:
            if catalog.part(need):
                walk(need, path + [name])
        done.add(name)

    for part in catalog.parts:
        walk(part.id, [])


def parse_catalog(text):
    try:
        data = tomllib.loads(text)
    except tomllib.TOMLDecodeError as error:
        # A part that is declared twice ends here too.
        raise CatalogError(f"catalog: {error}") from error
    unknown = set(data) - {"schema", "frameworks", "capabilities", "sensors", "part"}
    if data.get("schema") != 1 or unknown:
        raise CatalogError(f"catalog: schema 1 is expected, unknown keys {sorted(unknown)}")
    frameworks = data.get("frameworks", {})
    capabilities = data.get("capabilities", {})
    for name, count in capabilities.items():
        if count not in ("one", "many"):
            raise CatalogError(f"capability {name}: 'one' or 'many'")
    parts = tuple(_part(name, table, frameworks) for name, table in data.get("part", {}).items())
    catalog = Catalog(parts, tuple(capabilities.items()), tuple(frameworks.items()),
                      _texts("sensors.unserved", data.get("sensors", {}).get("unserved", [])))
    names = {part.id for part in parts}
    if names & set(capabilities):
        raise CatalogError(f"both a part and a capability: {sorted(names & set(capabilities))}")
    provided = {name for part in parts for name in part.provides}
    for part in parts:
        for name in part.provides:
            if name not in capabilities:
                raise CatalogError(f"part {part.id}: provides the unknown capability {name}")
        for name in part.requires:
            if name not in names and name not in provided:
                raise CatalogError(f"part {part.id}: requires {name}, which is no part and nothing provides it")
        for name in part.conflicts:
            if name not in names:
                raise CatalogError(f"part {part.id}: conflicts with the unknown part {name}")
    _single_owners(parts)
    for port in catalog.unserved:
        if any(port in part.ports for part in parts):
            raise CatalogError(f"{port} has a driver and is listed as unserved")
    _no_cycles(catalog)
    return catalog


def load_catalog(path):
    return parse_catalog(pathlib.Path(path).read_text(encoding="utf-8"))


def check_project(catalog, root):
    """What the catalog says about files and ports has to be true."""
    root = pathlib.Path(root)
    for part in catalog.parts:
        for source in part.sources:
            if not (root / source).is_dir() if source.endswith("/") else not (root / source).is_file():
                raise CatalogError(f"part {part.id}: no such file or folder: {source}")
        if part.header and not any((root / folder / part.header).is_file() for folder in ("src", "include")):
            raise CatalogError(f"part {part.id}: no such header: {part.header}")
        local = list(part.lib_dirs) + [lib.spec.removeprefix("symlink://") for lib in part.libs
                                       if lib.spec.startswith("symlink://")]
        for folder in local:
            if not (root / folder).is_dir():
                raise CatalogError(f"part {part.id}: no such folder: {folder}")
    text = (root / "include/sensor.h").read_text(encoding="utf-8")
    defined = set(re.findall(r"^#define\s+(PORT_\w+)", text, re.M))
    named = set(catalog.unserved).union(*(part.ports for part in catalog.parts))
    if defined != named:
        raise CatalogError("ports of include/sensor.h and of the catalog differ: "
                           f"missing {sorted(defined - named)}, unknown {sorted(named - defined)}")


def board_macros(root, board):
    """The FW_HAS_... macros that the profile of a board defines."""
    path = pathlib.Path(root) / "include/board/profiles" / f"{board}.h"
    if not re.fullmatch(r"\w+", board) or not path.is_file():
        raise ProductError(f"no board profile include/board/profiles/{board}.h")
    text = path.read_text(encoding="utf-8", errors="replace")
    # buoy_carrier.h goes on top of a board and is no board.
    if not re.search(r"\bownProfile\b", text):
        raise ProductError(f"include/board/profiles/{board}.h is not the profile of a board")
    return frozenset(re.findall(r"^[ \t]*#[ \t]*define[ \t]+(FW_HAS_\w+)[ \t]+1\b", text, re.M))


def framework_of(catalog, platform):
    for name, version in catalog.frameworks:
        if f"/{version}/" in platform:
            return name
    raise ProductError(f"unknown platform {platform}: add it to [frameworks] of the catalog "
                       "after checking what the parts need from it")


def lib_name(spec):
    """The name in the manifest of a library, which lib_ignore takes."""
    return spec.split("@")[0].rstrip().rsplit("/", 1)[-1]


def _defines(env, build_flags):
    """Name and value of every -D, read as PlatformIO does: without the quotes, and -D NAME too."""
    try:
        words = shlex.split(build_flags)
    except ValueError:
        raise ProductError(f"env {env}: build_flags or build_src_flags have a quote that does not end") from None
    for word, following in zip(words, words[1:] + [""]):
        if word.startswith("-D"):
            name, _, value = (word[2:].strip() or following).partition("=")
            yield name, value


def _check_flags(catalog, env, build_flags):
    """A second choice in build_flags would disagree with the plan sooner or later."""
    found = []
    for name, value in _defines(env, build_flags):
        if name == "FW_BOARD":
            found.append(f"-DFW_BOARD={value} (use custom_board = {value})")
        if name in MOVED_TO_PROFILE:
            found.append(f"-D{name} (the board profile owns it now, with {MOVED_TO_PROFILE[name]})")
        if name.startswith("FW_HAS_"):
            found.append(f"-D{name} (the board profile defines it)")
        for part in catalog.parts:
            if name in (define.split("=")[0] for define in part.defines):
                # For a part that only comes along, name those that bring it.
                choices = [other.id for other in catalog.parts if part.id in other.requires and other.provides]
                found.append(f"-D{name} (use custom_features = {' or '.join(choices or [part.id])})")
            elif name in (define.split("=")[0] for define in part.off_defines):
                found.append(f"-D{name} (use custom_features = -{part.id})")
    if found:
        raise ProductError(f"env {env}: remove these from build_flags or build_src_flags: "
                           + ", ".join(dict.fromkeys(found)))


def _check_names(env, options):
    """A misspelled option would leave its default without a word. The platform has
    custom_ options of its own, so only a name close to one of ours stops."""
    ours = [name.removeprefix("custom_") for name in OPTIONS if name.startswith("custom_")]
    for name in options:
        if name.startswith("custom_") and name not in OPTIONS:
            close = difflib.get_close_matches(name.removeprefix("custom_"), ours, 1, 0.75)
            if close:
                raise ProductError(f"env {env}: unknown option {name}: did you mean custom_{close[0]}?")


def product_from_options(catalog, env, options):
    """The product of an env, from its options as texts."""
    def words(name):
        return tuple(options.get(name, "").replace(",", " ").split())

    _check_names(env, options)
    _check_flags(catalog, env, options.get("build_flags", "") + "\n" + options.get("build_src_flags", ""))
    shipping = options.get("custom_shipping", "").strip() or "yes"
    if shipping not in ("yes", "no"):
        raise ProductError(f"env {env}: custom_shipping is yes or no")
    board = options.get("custom_board", "").strip()
    if not board:
        raise ProductError(f"env {env}: custom_board is not set: a header of include/board/profiles, "
                           "or own_board")
    try:
        framework = framework_of(catalog, options.get("platform", ""))
    except ProductError as error:
        raise ProductError(f"env {env}: {error}") from error
    return Product(env, board, framework, words("custom_features"), words("custom_sensors") or ALL,
                   options.get("custom_firmware_name", "").strip() or env, shipping == "yes")


def _asked_features(catalog, product):
    """The parts that custom_features adds and those it removes."""
    added, removed = [], []
    for word in product.features:
        name = word.removeprefix("-")
        part = catalog.part(name)
        where = f"env {product.env}: custom_features {word}"
        if not part:
            raise ProductError(f"{where}: unknown feature")
        if part.kind == "sensor":
            raise ProductError(f"{where}: a sensor, name it in custom_sensors")
        if word.startswith("-"):
            if not part.default:
                raise ProductError(f"{where}: only a default feature can be removed")
            removed.append(name)
        elif part.kind == "base":
            raise ProductError(f"{where}: every product has it")
        elif part.board_only:
            raise ProductError(f"{where}: the board profile owns it, with {part.board}")
        else:
            added.append(name)
    return added, removed


def _asked_sensors(catalog, product):
    """The sensors that custom_sensors names and those it takes out of all."""
    every = [part.id for part in catalog.parts if part.kind == "sensor"]
    words = product.sensors
    if words == ("none",):
        return [], []
    chosen, removed = list(every) if "all" in words else [], []
    for word in words:
        if word == "all":
            continue
        name = word.removeprefix("-")
        if name not in every:
            raise ProductError(f"env {product.env}: custom_sensors {word}: unknown sensor")
        if word.startswith("-"):
            if "all" not in words:
                raise ProductError(f"env {product.env}: custom_sensors {word}: nothing to remove it from, "
                                   "start with all")
            removed.append(name)
        elif name not in chosen:
            chosen.append(name)
    return [name for name in chosen if name not in removed], removed


def _close(catalog, product, board):
    """Every part of the product with the chain that brought it in."""
    added, removed = _asked_features(catalog, product)
    sensors, dropped = _asked_sensors(catalog, product)
    chains = {}
    for part in catalog.parts:
        if part.kind == "base":
            chains[part.id] = (f"{part.id} (base)",)
        elif part.board and part.board in board:
            chains[part.id] = (f"{part.id} ({part.board} of board {product.board})",)
        elif part.id in added:
            chains[part.id] = (f"{part.id} (custom_features)",)
        elif part.default and part.id not in removed:
            chains[part.id] = (f"{part.id} (default)",)
    for name in sensors:
        chains[name] = (f"{name} (custom_sensors)",)
    waiting = [part.id for part in catalog.parts if part.id in chains]
    for name in waiting:  # Grows while it is walked.
        for need in catalog.part(name).requires:
            if not catalog.part(need) or need in chains:
                continue
            chain = chains[name] + (need,)
            if need in removed or need in dropped:
                raise ProductError(f"env {product.env}: {' -> '.join(chain)}: the product removes {need}")
            chains[need] = chain
            waiting.append(need)
    return chains


def _check(catalog, env, chains):
    def path(name):
        return " -> ".join(chains[name])

    selected = [part for part in catalog.parts if part.id in chains]
    providers = {}
    for part in selected:
        for name in part.provides:
            providers.setdefault(name, []).append(part.id)
    for part in selected:
        for need in part.requires:
            if not catalog.part(need) and need not in providers:
                could = ", ".join(other.id for other in catalog.parts if need in other.provides)
                raise ProductError(f"env {env}: {path(part.id)}: needs '{need}', and no selected part "
                                   f"provides it ({could} do)")
        for other in part.conflicts:
            if other in chains:
                raise ProductError(f"env {env}: {path(part.id)} conflicts with {path(other)}")
    for name, count in catalog.capabilities:
        if count == "one" and len(providers.get(name, [])) > 1:
            raise ProductError(f"env {env}: only one '{name}' can be: "
                               + " and ".join(path(part) for part in providers[name]))


def _once(items):
    return tuple(dict.fromkeys(items))


def resolve(catalog, product, board):
    """The plan of a product on a board with these macros. board_macros() reads them."""
    if product.framework not in dict(catalog.frameworks):
        raise ProductError(f"env {product.env}: unknown framework {product.framework}")
    chains = _close(catalog, product, board)
    _check(catalog, product.env, chains)
    selected = [part for part in catalog.parts if part.id in chains]
    left_out = [part for part in catalog.parts if part.id not in chains]
    # Also those of another framework: on a later core the framework's PPP serves the part.
    named = {lib_name(lib.spec) for part in selected for lib in part.libs}
    absent = [lib_name(lib.spec) for part in left_out for lib in part.libs if lib_name(lib.spec) not in named]
    return Plan(
        env=product.env,
        board=product.board,
        framework=product.framework,
        firmware_name=product.firmware_name or product.env,
        shipping=product.shipping,
        parts=tuple((part.id, chains[part.id]) for part in selected),
        sources=tuple(sorted(source for part in selected for source in part.sources)),
        excluded=tuple(sorted(source for part in left_out for source in part.sources)),
        libs=_once(lib.spec for part in selected for lib in part.libs
                   if lib.framework in ("", product.framework)),
        lib_dirs=_once(folder for part in selected for folder in part.lib_dirs),
        lib_ignore=_once([name for part in selected for name in part.lib_ignore] + absent),
        other_links=tuple(lib_name(lib.spec) for part in selected for lib in part.libs
                          if lib.spec.startswith("symlink://") and lib.framework not in ("", product.framework)),
        defines=_once([f"FW_BOARD={product.board}"]
                      + [define for part in selected for define in part.defines]
                      + [define for part in left_out for define in part.off_defines]),
        hooks=tuple(Hook(stage, part.header, symbol) for part in selected for stage, symbol in part.hooks),
        wraps=_once(symbol for part in selected for symbol in part.wraps),
    )


def read_config(path, root=ROOT):
    """platformio.ini with its extra_configs, without PlatformIO."""
    config = configparser.ConfigParser(interpolation=None, strict=False, inline_comment_prefixes=(";",),
                                       comment_prefixes=(";", "#"))
    if not config.read(path, encoding="utf-8"):
        raise ProductError(f"cannot read {path}")
    extra = config.get("platformio", "extra_configs", fallback="").split()
    config.read([root / name for name in extra], encoding="utf-8")
    return config


def envs_of(config):
    return [name[4:] for name in config.sections() if name.startswith("env:")]


def env_options(config, env):
    """The options of an env, with [env], extends and ${section.option}."""
    def raw(name):
        if not config.has_section(f"env:{name}"):
            raise ProductError(f"no env {name}")
        own = dict(config[f"env:{name}"])
        parent = own.pop("extends", "")
        return {**(raw(parent.removeprefix("env:")) if parent else {}), **own}

    def expand(text):
        return re.sub(r"\$\{([^.}]+)\.([^}]+)\}", lambda found: expand(config[found[1]][found[2]]), text)

    common = dict(config["env"]) if config.has_section("env") else {}
    return {key: expand(value) for key, value in {**common, **raw(env)}.items()}


def options_from(get, names):
    """OPTIONS as texts, and the other custom_ names of the env, without a value.
    get(name) gives a text, or the list that PlatformIO makes of some."""
    values = {name: get(name) for name in OPTIONS}
    texts = {name: "\n".join(value) if isinstance(value, list) else value for name, value in values.items()}
    return {**{name: "" for name in names if name.startswith("custom_")}, **texts}


def project_options(path, env):
    """The options of an env, as PlatformIO resolves them where its Python runs this."""
    try:
        from platformio.project.config import ProjectConfig
    except ImportError:
        options = env_options(read_config(path), env)
        return options_from(lambda name: options.get(name, ""), options)
    config = ProjectConfig(str(path))
    if env not in config.envs():
        raise ProductError(f"no env {env}")
    return options_from(lambda name: config.get(f"env:{env}", name, ""), config.options(f"env:{env}"))


def plan_of(catalog, env, options, root=ROOT):
    made = product_from_options(catalog, env, options)
    try:
        macros = board_macros(root, made.board)
    except ProductError as error:
        raise ProductError(f"env {env}: {error}") from error
    return resolve(catalog, made, macros)


def explain(catalog, plan):
    """Why each part is in, and what the plan gives to the build."""
    shipped = "" if plan.shipping else ", not shipped"
    lines = [f"env {plan.env}: board {plan.board}, framework {plan.framework}, "
             f"firmware {plan.firmware_name}{shipped}", "parts in:"]
    lines += ["  " + " -> ".join(chain) for _, chain in plan.parts]
    lines.append("parts out: " + (" ".join(part.id for part in catalog.parts if not plan.has(part.id)) or "-"))
    for title, values in (("defines", plan.defines), ("libs", plan.libs), ("lib_extra_dirs", plan.lib_dirs),
                          ("lib_ignore", plan.lib_ignore), ("wraps", plan.wraps), ("sources of parts", plan.sources),
                          ("sources left out", plan.excluded)):
        lines.append(f"{title}:" if values else f"{title}: -")
        lines += [f"  {value}" for value in values]
    return "\n".join(lines) + "\n"


def write_if_changed(path, text):
    """An unchanged file keeps its time, so that nothing is built again for it."""
    path = pathlib.Path(path)
    data = text.encode("utf-8")
    if path.is_file() and path.read_bytes() == data:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def parts_header(catalog, plan):
    """The calls of src/main.cpp into the parts of the plan. A stage without a part is empty."""
    lines = ["// Generated by tools/product.py from product/catalog.toml. Do not edit.", "#pragma once", ""]
    lines += [f'#include "{header}"' for header in _once(hook.header for hook in plan.hooks)]
    lines += ["", "namespace fw::product {", ""]
    for stage in STAGES:
        calls = "".join(f" ::{hook.symbol}();" for hook in plan.hooks if hook.stage == stage)
        lines.append(f"inline void {stage}() {{{calls}{' ' if calls else ''}}}")
    lines += ["", "} // namespace fw::product", ""]
    return "\n".join(lines)


# What the C++ sources read of the plan: (file name, function(catalog, plan) giving its text).
HEADERS = (("product_parts.h", parts_header),
           ("sensor_families.h", lambda catalog, plan: product_sensors.family_header(catalog)),
           ("sensor_drivers.h", product_sensors.driver_header))


def generate(catalog, plan, folder):
    """The files of an env. Every build resolves the plan again from the catalog, the
    profile and the ini, so they follow those."""
    folder = pathlib.Path(folder)
    write_if_changed(folder / "plan.txt", explain(catalog, plan))
    for name, text in HEADERS:
        write_if_changed(folder / name, text(catalog, plan))


def main(argv):
    parser = argparse.ArgumentParser(prog="tools/product.py", description="The plan of an env.")
    parser.add_argument("command", choices=("explain", "generate"))
    parser.add_argument("env")
    parser.add_argument("folder", nargs="?", help="of generate")
    parser.add_argument("-c", "--config", default=ROOT / "platformio.ini")
    args = parser.parse_args(argv)
    if (args.command == "generate") != bool(args.folder):
        parser.error("generate ENV DIR, or explain ENV")
    try:
        catalog = load_catalog(ROOT / "product/catalog.toml")
        check_project(catalog, ROOT)
        plan = plan_of(catalog, args.env, project_options(pathlib.Path(args.config).resolve(), args.env))
    except (CatalogError, ProductError) as error:
        sys.exit(str(error))
    if args.folder:
        generate(catalog, plan, args.folder)
    else:
        sys.stdout.write(explain(catalog, plan))


if __name__ == "__main__":
    main(sys.argv[1:])
