"""Make keys and batches with the real script, for the test of the device code."""
import os
import re
import subprocess
import sys
import time
from pathlib import Path

root = Path(__file__).resolve().parents[2]
work = Path(sys.argv[1])
sys.path.insert(0, str(root / "tools"))
import signed_at as tool  # noqa: E402

os.environ["XDG_STATE_HOME"] = str(work / "state")


def run(*args):
    return subprocess.run([sys.executable, "-B", str(root / "tools/signed_at.py"), *args],
                          check=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True).stdout


def text(value):
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"').replace("?", "\\?") + '"'


out = ["// Made by cases.py", f"static const uint32_t signedAt = {int(time.time())};"]


def key(name, height):
    path = str(work / f"{name}.key")
    run("keygen", "--key", path, "--height", str(height))
    out.append(f"static const char {name}[] = {text(run('export', '--key', path).strip())};")
    return path


ids = {"N0CALL-10": "0000A1B2C3D4", "N0CALL-11": "0000A1B2C3D5"}


def batch(name, path, sender, to, *commands, expiry=("--valid", "24")):
    lines = run("sign", "--yes", "--key", path, "--from", sender, "--to", to, "--device", ids[to], *expiry, "--", *commands).splitlines()
    out.append(f"static const Signed {name} = {{{text(sender)}, {text(to)}, {text('^'.join(commands))}, "
               f"{{{', '.join(map(text, lines))}}}}};")


small = key("smallKey", 5)
long_commands = ["AT+IGATE_COMMENT=" + "two  spaces, a colon: and a percent %s" + "x" * 30,
                 "AT+TRK_COMMENT=" + "y" * 90, "AT+DIGI_EN?"]
joined = "^".join(long_commands)
# Put a space at the end of the first part, where messages lose it.
cut = tool.PART_CHARS - tool.HEAD_CHARS - 1
long_commands[0] = long_commands[0][:cut] + " " + long_commands[0][cut + 1:]
batch("one", small, "N0CALL-7", "N0CALL-10", "AT+DIGI_EN=1")
batch("three", small, "N0CALL-7", "N0CALL-10", *long_commands)
batch("other", small, "K1ABC", "N0CALL-10", "AT+DIGI_EN=0", "AT+SAVECONFIG")
batch("elsewhere", small, "N0CALL-7", "N0CALL-11", "AT+DIGI_EN=0")
batch("full", small, "N0CALL-7", "N0CALL-10", "AT+TITLE=" + "z" * (tool.COMMAND_CHARS - 9))
big_one = key("lossKey", 10)
batch("lossy", big_one, "N0CALL-7", "N0CALL-10", "AT+DIGI_EN=1", "AT+SAVECONFIG")
packets = run("resend", "--key", big_one, "000", "--tnc2")
out.append(f"static const char lossyPackets[] = {text(packets).replace(chr(10), chr(92) + 'n')};")
# A trial, and the message that confirms it.
trial = run("sign", "--yes", "--tnc2", "--key", big_one, "--from", "N0CALL-7", "--to", "N0CALL-10", "AT+RF_FREQ=433.775")
out.append(f"static const char trialPackets[] = {text(trial).replace(chr(10), chr(92) + 'n')};")
for name, option in (("trialConfirm", []), ("trialConfirmPacket", ["--tnc2"])):
    line = run("confirm", "--yes", "--key", big_one, *option, "001").strip()
    out.append(f"static const char {name}[] = {text(line)};")
batch("endless", big_one, "N0CALL-7", "N0CALL-10", "AT+DIGI_EN=1", expiry=("--no-expiry",))
out.append(f"static const char smallKeyLater[] = {text(run('export', '--key', small).strip())};")
big = key("bigKey", 10)
run("skip", "--key", big, "1023")
batch("last", big, "N0CALL", "N0CALL-10", "AT+RESET")

# RFC 9858, Appendix A.1: the private values of its test case for this
# parameter set. The public key below is the one printed there.
key_id, seed = bytes(range(0x20, 0x30)), bytes(range(24))
nodes = tool.tree(key_id, [tool.leaf((key_id, seed, 5, q)) for q in range(32)])
public = tool.u32(0x0A) + tool.u32(8) + key_id + nodes[1]
assert public.hex() == ("0000000a00000008202122232425262728292a2b2c2d2e2f"
                        "2c571450aed99cfb4f4ac285da14882796618314508b12d2")
message = b"Test message for SHA256-192\n"
randomizer = bytes.fromhex("0b5040a18c1b5cabcbc85b047402ec6294a30dd8da8fc3da")
signature = tool.sign_message(key_id, seed, nodes, 5, randomizer, message)
assert signature[24:48].hex() == "e13b9f0875f09361dc77fcc4481ea463c073716249719193"
assert tool.verify_message(public, 5, signature, message)
for name, data in (("rfcKey", public), ("rfcSignature", signature), ("rfcMessage", message)):
    out.append(f"static const uint8_t {name}[] = {{{', '.join(map(str, data))}}};")

# RFC 8554, Appendix F, test case 2: the second-level key, which uses 32-byte hashes.
tool.N, tool.CHAINS = 32, 34
key_id = bytes.fromhex("215f83b7ccb9acbcd08db97b0d04dc2b")
seed = bytes.fromhex("a1c4696e2608035a886100d05cd99945eb3370731884a8235e2fb3d4d71f2547")
nodes = tool.tree(key_id, [tool.leaf((key_id, seed, 5, q)) for q in range(32)])
assert nodes[1].hex() == "a1cd035833e0e90059603f26e07ad2aad152338e7a5e5984bcd5f7bb4eba40b7"

(work / "cases.inc").write_text("\n".join(out) + "\n")
assert not re.search(r"[{|~]", "".join(run("resend", "--key", small, "001")))

# Every command that the handler knows, with the rule of the script. The device must agree.
sources = "".join((root / "src/commands" / name).read_text() for name in ("handleATCommand.cpp", "log_commands.cpp"))
names = set(re.findall(r'"AT\+([A-Z0-9_]+)', sources))
table = re.findall(r'^    (SETTING|SECRET|PIN|ROW|RADIO|RADIO_PIN)\("([A-Z0-9_]+)"', (root / "src/commands/setting_commands.cpp").read_text(), re.M)
names |= {name for kind, name in table if not kind.startswith("RADIO")}
names |= {prefix + name for prefix in ("RF_", "RF1_") for kind, name in table if kind.startswith("RADIO")}
# The lists still have commands that no firmware has answered: their code was a comment.
never = {f"{station}_TLM_{part}" for station in ("TRK", "DIGI", "IGATE") for part in ("AVG", "SENSOR", "PRECISION", "OFFSET")}
never |= {"WX_SENSOR_ENABLE", "WX_SENSOR_AVG", "WX_SENSOR_CH"}
assert not never & names
unknown = (tool.SETTINGS | tool.TRIAL_SETTINGS) - names - never
assert not unknown, f"No such command: {unknown}"
commands = [f"AT+{name}{end}" for name in sorted(names) for end in ("", "?", "=1", "?x")]
(work / "rules.inc").write_text("static const struct { const char *command; Rule rule; } scriptRules[] = {\n" + "".join(
    f"    {{{text(c)}, Rule::{tool.rule_of(c).capitalize()}}},\n" for c in commands) + "};\n")
# The queries that handleATCommand() answers with "***". Setting one must be refused.
secret = [name for kind, name in table if kind == "SECRET"]
assert len(secret) == 11 and not set(secret) & (tool.SETTINGS | tool.TRIAL_SETTINGS)
