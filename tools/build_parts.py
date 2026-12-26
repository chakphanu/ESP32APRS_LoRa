# Gives the plan of tools/product.py for this env to PlatformIO: the macros, the libraries,
# and the sources that no part of the plan asks for.
import os
import sys

Import("env")

ROOT = env.subst("$PROJECT_DIR")
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.dont_write_bytecode = True
import product  # noqa: E402

try:
    catalog = product.load_catalog(os.path.join(ROOT, "product/catalog.toml"))
    product.check_project(catalog, ROOT)
    names = env.GetProjectConfig().options("env:" + env["PIOENV"])
    plan = product.plan_of(catalog, env["PIOENV"],
                           product.options_from(lambda name: env.GetProjectOption(name, ""), names), ROOT)
except (product.CatalogError, product.ProductError) as error:
    sys.stderr.write("Error: %s\n" % error)
    env.Exit(1)

generated = env.subst("$BUILD_DIR/generated")
product.generate(catalog, plan, generated)
# The same folder in every build of the env, so a changed header rebuilds only its users.
env.Append(CPPPATH=[generated])
env["FIRMWARE_NAME"] = plan.firmware_name
env["FIRMWARE_SHIPPING"] = plan.shipping
# Before anything clones env: the framework and the libraries read these macros too.
env.Append(CPPDEFINES=[tuple(define.split("=", 1)) if "=" in define else define for define in plan.defines])

# As two words of the linker: a build with custom_sdkconfig removes "-Wl,--wrap=log_printf".
env.Append(LINKFLAGS=["-Wl,--wrap,%s" % name for name in plan.wraps])

# The library finder reads these from the config after the pre scripts, and installs what
# is missing. What an env of a user lists itself stays.
own = env.GetProjectOption("lib_deps", [])
kept = {product.lib_name(spec) for spec in own}
for option, values in (("lib_deps", plan.libs), ("lib_extra_dirs", plan.lib_dirs),
                       ("lib_ignore", [name for name in plan.lib_ignore if name not in kept])):
    merged = list(dict.fromkeys([*env.GetProjectOption(option, []), *values]))
    if merged:
        env.GetProjectConfig().set("env:" + env["PIOENV"], option, merged)

# A link that an earlier platform of the env left behind would hide the framework library.
for name in plan.other_links:
    link = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env["PIOENV"], name + ".pio-link")
    if os.path.isfile(link):
        os.remove(link)


def left_out(build_env, node):
    path = os.path.relpath(node.srcnode().get_abspath(), ROOT).replace(os.sep, "/")
    for source in plan.excluded:
        if path.startswith(source) if source.endswith("/") else path == source:
            return None
    return node


env.AddBuildMiddleware(left_out, "*")

SHARED_DIR = env.Dir("$PROJECT_BUILD_DIR").get_abspath()


# A srcFilter that leaves the srcDir of its library, as "../port" of libsodium, puts the object
# beside the folders of the envs, where each env takes what another one has built. Such an
# object goes into the folder of its env. Added last: what it returns is no source any more.
def keep_in_env(build_env, node):
    path = os.path.relpath(node.get_abspath(), SHARED_DIR)
    if path.split(os.sep)[0] in (env["PIOENV"], os.pardir):
        return node
    return build_env.Object(os.path.join("$BUILD_DIR", "outside", path + ".o"), node.srcnode())


env.AddBuildMiddleware(keep_in_env, "*")
