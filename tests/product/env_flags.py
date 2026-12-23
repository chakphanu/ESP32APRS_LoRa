"""The -D flags that the build of an env has from the plan and from its own build_flags,
for a suite that compiles for every env on the host."""
import pathlib
import shlex
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.dont_write_bytecode = True
import product

CATALOG = product.load_catalog(ROOT / "product/catalog.toml")
CONFIG = product.read_config(ROOT / "platformio.ini")


def envs():
    return product.envs_of(CONFIG)


def flags_of(env):
    """Of build_flags only what the env adds: ${...} of its base is left alone."""
    plan = product.plan_of(CATALOG, env, product.env_options(CONFIG, env))
    own = shlex.split(CONFIG[f"env:{env}"].get("build_flags", ""))
    return [f"-D{define}" for define in plan.defines] + [flag for flag in own if flag.startswith("-D")]
