#!/usr/bin/env python3
"""Sign AT commands for an ESP32APRS device and print them as APRS messages.

The signature is LMS (RFC 8554) with SHA-256/192 and W=8 (RFC 9858, NIST
SP 800-208). It stays safe against a quantum computer and needs only Python 3.

    signed_at.py keygen --key my.key
    signed_at.py export --key my.key > device-key.txt     (upload this file)
    signed_at.py sign --key my.key --from N0CALL --to N0CALL-10 \\
        --device A1B2C3D4E5F6 "AT+DIGI_EN=1" "AT+SAVECONFIG"
    signed_at.py resend --key my.key 004 BDz              (parts the device misses)
    signed_at.py confirm --key my.key 004                 (keep settings on trial)
    signed_at.py status --key my.key

Every signature uses up one index of the key. Using an index twice lets others
forge commands. So a key signs only on the computer that made it, which keeps
a record of the used indexes. To move for good, see "takeover".

The commands travel as readable text. Never put a password in one.
"""
import argparse
import base64
import contextlib
import fcntl
import hashlib
import json
import os
import re
import secrets
import sys
import tempfile
import time
from multiprocessing import Pool
from pathlib import Path

N = 24  # Bytes of a SHA-256/192 hash.
CHAINS = 26  # 24 for the message hash, 2 for its checksum.
OTS_TYPE = 8  # LMOTS_SHA256_N24_W8
LMS_TYPES = {5: 0x0A, 10: 0x0B}  # Tree height: LMS_SHA256_M24_H5 and _H10

# These must match src/messaging/signed_*.h and signed_*.cpp. A test compares them.
LABEL = "ESP32APRS signed AT 3"
CONFIRM_LABEL = "ESP32APRS confirm trial 3"
SECRET_CHARS = 32  # 160 random bits.
HASH_CHARS = 39  # 192 bits.
PART_CHARS = 62
EXPIRY_CHARS = 4
CHECK_CHARS = 6
HEAD_CHARS = EXPIRY_CHARS + CHECK_CHARS
COMMAND_CHARS = 4 * PART_CHARS - HEAD_CHARS
SEPARATOR = "^"
DIGITS = "0123456789ABCDEFGHIJKLMNOPQRSTUV"
TLM = "TLM_AVG TLM_INTERVAL TLM_OFFSET TLM_PRECISION TLM_SENSOR"
STATION = f"ALT BCN COMMENT GPS INTERVAL LAT LOC2INET LOC2RF LON PATH PHG STATUS STS_INTERVAL SYMBOL TIMESTAMP {TLM}"
RADIO = "EN MODE FREQ FREQ_OFFSET BW BR SF CR SYNC POWER PREAMABLE LNA AX25 SHAPING ENCODING RX_BOOST CAD"
SETTINGS = {prefix + name for prefix, names in (
    ("IGATE_", f"{STATION} FILTER OBJECT"),
    ("DIGI_", f"{STATION} AUTO DELAY EN"),
    ("TRK_", "ALT ALTITUDE COMMENT COMPRESS DX EN GPS HSPEED INTERVAL ITEM LAT LOC2INET LOC2RF LOG LON LSPEED MAXINTERVAL "
             "MICE_TYPE MINANGLE MININTERVAL PATH RSSI SAT SLOWINTERVAL SMARTBEACON STATUS STS_INTERVAL SYMBOL SYMMOVE "
             f"SYMSTOP TIMESTAMP {TLM}"),
    ("WX_", "2INET 2RF ALT COMMENT EN FLAGE GPS INTERVAL LAT LON OBJECT PATH SENSOR_AVG SENSOR_CH SENSOR_ENABLE TIMESTAMP "
            "TLM_INTERVAL"),
    ("TLM0_", "2INET 2RF COMMENT DATA_INTERVAL EN INFO_INTERVAL PATH"),
    ("", "RF2INET INET2RF RF2INETFILTER INET2RFFILTER DIGIFILTER CONTRAST DIM DISP_BRIGHTNESS DISPFILTER DISP_FLIP DISPINET "
         "DISPRF H_UP OLED_TIMEOUT RX_DISPLAY TX_DISPLAY TITLE TIMEZONE")) for name in names.split()}
TRIAL_SETTINGS = {prefix + name for prefix, names in (
    ("RF_", RADIO), ("RF1_", RADIO),
    ("", "IGATE_EN TX_TIMESLOT WIFI_MODE WIFI_POWER WIFI0EN WIFI1EN WIFI2EN WIFI3EN WIFI4EN")) for name in names.split()}


class Stop(Exception):
    """A reason to stop that the user can act on."""


# ---------- LMS, RFC 8554 ----------

def digest(*parts):
    return hashlib.sha256(b"".join(parts)).digest()[:N]


def u32(value):
    return value.to_bytes(4, "big")


def chain(prefix, i, value, start, end):
    """Hash one Winternitz chain from step start to step end."""
    head = prefix + i.to_bytes(2, "big")
    sha = hashlib.sha256
    for j in range(start, end):
        value = sha(head + bytes((j,)) + value).digest()[:N]
    return value


def chain_start(key_id, seed, q, i):
    # RFC 8554, Appendix A.
    return digest(key_id, u32(q), i.to_bytes(2, "big"), b"\xff", seed)


def leaf(job):
    key_id, seed, height, q = job
    prefix = key_id + u32(q)
    ends = [chain(prefix, i, chain_start(key_id, seed, q, i), 0, 255) for i in range(CHAINS)]
    return digest(key_id, u32((1 << height) + q), b"\x82\x82", digest(prefix, b"\x80\x80", *ends))


def tree(key_id, leaves):
    """All nodes, numbered as in the RFC: 1 is the root, leaves come last."""
    count = len(leaves)
    nodes = [b""] * count + leaves
    for r in range(count - 1, 0, -1):
        nodes[r] = digest(key_id, u32(r), b"\x83\x83", nodes[2 * r], nodes[2 * r + 1])
    return nodes


def chain_lengths(key_id, q, randomizer, message):
    hashed = digest(key_id, u32(q), b"\x81\x81", randomizer, message)
    return hashed + sum(255 - b for b in hashed).to_bytes(2, "big")


def sign_message(key_id, seed, nodes, q, randomizer, message):
    """The signature without its index and type fields, which the device knows."""
    prefix = key_id + u32(q)
    out = [randomizer]
    for i, steps in enumerate(chain_lengths(key_id, q, randomizer, message)):
        out.append(chain(prefix, i, chain_start(key_id, seed, q, i), 0, steps))
    node = len(nodes) // 2 + q
    while node > 1:
        out.append(nodes[node ^ 1])
        node //= 2
    return b"".join(out)


def standard_signature(height, q, short):
    """The signature with every field of RFC 8554."""
    ots = N * (1 + CHAINS)
    return u32(q) + u32(OTS_TYPE) + short[:ots] + u32(LMS_TYPES[height]) + short[ots:]


def verify_message(public, q, short, message):
    height = {t: h for h, t in LMS_TYPES.items()}[int.from_bytes(public[:4], "big")]
    key_id, root = public[8:24], public[24:]
    fields = [short[i:i + N] for i in range(0, len(short), N)]
    if len(short) != N * (1 + CHAINS + height) or q >> height:
        return False
    prefix = key_id + u32(q)
    steps = chain_lengths(key_id, q, fields[0], message)
    ends = [chain(prefix, i, fields[1 + i], steps[i], 255) for i in range(CHAINS)]
    node = (1 << height) + q
    value = digest(key_id, u32(node), b"\x82\x82", digest(prefix, b"\x80\x80", *ends))
    for other in fields[1 + CHAINS:]:
        pair = (other, value) if node & 1 else (value, other)
        node //= 2
        value = digest(key_id, u32(node), b"\x83\x83", *pair)
    return value == root


# ---------- Messages ----------

def base32(value, digits):
    return "".join(DIGITS[value >> 5 * i & 31] for i in reversed(range(digits)))


def index_text(q):
    return base32(q, 3)


def index_value(text):
    if len(text) != 3 or any(c not in DIGITS for c in text):
        raise argparse.ArgumentTypeError(f"'{text}' is not a batch number: use the 3 characters after the '#'")
    return sum(DIGITS.index(c) << shift for c, shift in zip(text, (10, 5, 0)))


def callsign(text):
    call = re.sub(r"-0$", "", text.strip().upper())
    if not re.fullmatch(r"[A-Z0-9]{1,9}(-[A-Z0-9]{1,2})?", call) or len(call) > 9:
        raise Stop(f"'{text}' is not a callsign with an optional SSID")
    return call


def rule_of(command):
    if command in ("AT", "AT+SAVECONFIG", "AT+RESET", "AT+RESTART") or re.fullmatch(r"AT\+[A-Z0-9_]+\?", command):
        return "run"
    name = re.match(r"AT\+([A-Z0-9_]+)=", command)
    if name and name[1] in SETTINGS:
        return "run"
    return "trial" if name and name[1] in TRIAL_SETTINGS else "refused"


def device_id(text):
    value = text.strip().upper()
    if not re.fullmatch(r"[0-9A-F]{12}", value):
        raise argparse.ArgumentTypeError(f"'{text}' is not a device ID: use the 12 characters that its web page shows")
    return value


def is_trial(commands):
    return any(rule_of(command) == "trial" for command in commands)


def trial_start(hashed):
    """What a batch for a trial has before its commands."""
    return f"AT+TRIAL={hashed}{SEPARATOR}"


def secret_hash(key_id, device, q, secret):
    text = f"{CONFIRM_LABEL}\n{key_id.hex()}\n{device}\n{q}\n{secret}"
    return base32(int.from_bytes(digest(text.encode()), "big"), HASH_CHARS)


def join_commands(commands):
    cleaned = [c.strip() for c in commands]
    for command in cleaned:
        if not re.fullmatch(r"AT(\+[ -~]*)?", command):
            raise Stop(f"'{command}' does not start with AT or is not plain ASCII")
        if re.search(r"[{|~^]", command):
            raise Stop(f"'{command}' has one of {{ | ~ ^, which these messages cannot carry")
        if rule_of(command) == "refused":
            raise Stop(f"The device does not take '{command}' this way. See doc/firmware-signed-at.md for the list")
    if any(c in ("AT+RESET", "AT+RESTART") for c in cleaned[:-1]):
        raise Stop("AT+RESET must be the last command")
    if "AT+SAVECONFIG" in cleaned and set(cleaned[cleaned.index("AT+SAVECONFIG") + 1:]) - {"AT+RESET", "AT+RESTART"}:
        raise Stop("AT+SAVECONFIG must come after all other commands. Only AT+RESET may follow it")
    if is_trial(cleaned) and {"AT+SAVECONFIG", "AT+RESET", "AT+RESTART"} & set(cleaned):
        raise Stop("A setting that can cut the connection is on trial first. Leave out AT+SAVECONFIG and AT+RESET. "
                   "The device saves the settings when you confirm them")
    text = SEPARATOR.join(cleaned)
    start = trial_start("0" * HASH_CHARS) if is_trial(cleaned) else ""
    if len(start + text) > COMMAND_CHARS:
        raise Stop(f"{len(text)} characters of commands: one batch holds {COMMAND_CHARS - len(start)}"
                   f"{' if it needs a trial' if start else ''}")
    if not all(piece.strip() for piece in split("x" * HEAD_CHARS + start + text)):
        raise Stop("Too many spaces in a row")
    return text


def signed_text(device, sender, q, expiry, commands):
    return "\n".join((LABEL, device, sender, str(q), str(expiry), commands)).encode("ascii")


def encode(data):
    # Ascii85 uses only "!" to "u". The short form "z" for zeros is not used.
    return base64.a85encode(data).decode().replace("z", "!!!!!")


def split(text):
    return [text[i:i + PART_CHARS] for i in range(0, len(text), PART_CHARS)]


def make_parts(q, expiry, commands, short):
    """Messages by part letter: commands a, b, c, then z for the last; signature A to R."""
    head = "#" + index_text(q)
    parts = {}
    hours, signature = base32(expiry, EXPIRY_CHARS), encode(short)
    # Tells the device which parts belong together, if others send wrong ones.
    check = int.from_bytes(hashlib.sha256((hours + commands + signature).encode()).digest()[:4], "big") >> 2
    pieces = split(hours + base32(check, CHECK_CHARS) + commands)
    for i, piece in enumerate(pieces):
        last = i == len(pieces) - 1
        parts["z" if last else "abcd"[i]] = head + ("0123"[i] if last else "abcd"[i]) + piece
    for i, piece in enumerate(split(signature)):
        parts[chr(ord("A") + i)] = head + chr(ord("A") + i) + piece
    return parts


# ---------- Key file ----------

def write_durably(path, text):
    """Replace a file so that a power cut leaves the old or the new one."""
    fd, temporary = tempfile.mkstemp(dir=path.parent, prefix=path.name + ".")  # Mode 0600.
    try:
        with os.fdopen(fd, "w") as out:
            out.write(text)
            out.flush()
            os.fsync(out.fileno())
            if hasattr(fcntl, "F_FULLFSYNC"):  # On macOS fsync() stops at the cache of the drive.
                fcntl.fcntl(out.fileno(), fcntl.F_FULLFSYNC)
        os.replace(temporary, path)
    except BaseException:
        with contextlib.suppress(FileNotFoundError):
            os.unlink(temporary)
        raise
    folder = os.open(path.parent, os.O_RDONLY)
    try:
        os.fsync(folder)
    finally:
        os.close(folder)


class KeyFile:
    """An open and locked key file."""

    def __init__(self, path, data):
        self.path = path
        self.data = data
        self.height = data["height"]
        self.key_id = bytes.fromhex(data["id"])
        self.seed = bytes.fromhex(data["seed"])
        raw = base64.b64decode(data["leaves"])
        self.nodes = tree(self.key_id, [raw[i:i + N] for i in range(0, len(raw), N)])
        if len(self.nodes) != 2 << self.height:
            raise Stop(f"{path} is damaged")
        self.record = state_folder() / (data["id"] + ".next")

    @property
    def total(self):
        return 1 << self.height

    @property
    def next(self):
        return self.data["next"]

    def public(self):
        return u32(LMS_TYPES[self.height]) + u32(OTS_TYPE) + self.key_id + self.nodes[1]

    def recorded(self):
        """The next index in the record of this computer, or None without one."""
        try:
            return int(self.record.read_text())
        except FileNotFoundError:
            return None

    def require_record(self):
        if self.recorded() is None:
            raise Stop(
                f"This computer has no record of the signatures made with {self.path}. Another computer or another "
                "user may have used the same indexes, and using one twice lets others forge commands.\n"
                "Sign where the key was made, or make a new key. If that computer will never sign with this key "
                "again, see: takeover --help")

    def set_next(self, value):
        """Store on disk that every index below value is used."""
        self.data["next"] = value
        self.save()
        self.record.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
        write_durably(self.record, f"{value}\n")

    def save(self):
        write_durably(self.path, json.dumps(self.data, indent=1) + "\n")

    def take_index(self, batch):
        """Use up the next index. What is known of its batch, with the secret of
        a trial, gets to disk in the same write."""
        self.require_record()
        if self.recorded() > self.next:
            raise Stop(
                f"{self.path} is older than the last signature made on this computer: it says {self.next}, "
                f"but indexes below {self.recorded()} are used. Was it restored from a backup?\n"
                f"Run: skip --key {self.path} {self.recorded()}")
        if self.next >= self.total:
            raise Stop("This key has no signatures left. Make a new key and upload it.")
        q = self.next
        batches = self.data["batches"]
        batches[index_text(q)] = batch
        while len(batches) > 8:
            del batches[next(iter(batches))]
        self.set_next(q + 1)
        return q


def state_folder():
    """Records of the used indexes, apart from the key files. They expose a key
    file that was restored from a backup or copied from another computer."""
    base = Path(os.environ.get("XDG_STATE_HOME") or Path.home() / ".local/state")
    return base / "esp32aprs-signed-at"


@contextlib.contextmanager
def open_key(name):
    path = Path(name).resolve()  # Follow a link, so the real file is replaced.
    if not path.is_file():
        raise Stop(f"No key file {path}")
    if path.stat().st_mode & 0o077:
        raise Stop(f"Others can read {path}. Run: chmod 600 {path}")
    try:
        # Lock the key, not the file: there may be a copy with another name.
        key_id = bytes.fromhex(json.loads(path.read_text())["id"]).hex()
        folder = state_folder()
        folder.mkdir(parents=True, exist_ok=True, mode=0o700)
        fd = os.open(folder / f"{key_id}.lock", os.O_RDWR | os.O_CREAT, 0o600)
        try:
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                raise Stop(f"Another program is using the key in {path}") from None
            data = json.loads(path.read_text())  # Again, now that nobody changes it.
            if data["id"] != key_id:
                raise ValueError
            key = KeyFile(path, data)
        except BaseException:
            os.close(fd)
            raise
    except (ValueError, KeyError, TypeError):
        raise Stop(f"{path} is not a key file") from None
    try:
        yield key
    finally:
        os.close(fd)


def key_line(public, next_index):
    text = f"SAT1:{public.hex()}:{next_index}"
    return f"{text}:{hashlib.sha256(text.encode()).hexdigest()[:8]}"


# ---------- Commands ----------

def left(key):
    count = key.total - key.next
    note = " Make a new key soon." if count <= 20 else ""
    return f"{count} of {key.total} signatures left.{note}"


def show(parts, letters, args):
    for letter in letters:
        text = parts[letter]
        if args.tnc2:
            text = f"{args.source}>APE32L::{args.to:<9}:{text}"
        print(text)


def keygen(args):
    path = Path(args.key).resolve()
    if path.exists():
        raise Stop(f"{path} exists. Keys are never overwritten.")
    key_id, seed = secrets.token_bytes(16), secrets.token_bytes(N)
    print("Making the key, this takes a few seconds...", file=sys.stderr)
    jobs = [(key_id, seed, args.height, q) for q in range(1 << args.height)]
    with Pool() as pool:
        leaves = pool.map(leaf, jobs)
    data = {
        "warning": "Private key. It signs only on the computer that made it. Do not copy it to sign on two.",
        "height": args.height, "id": key_id.hex(), "seed": seed.hex(), "next": 0,
        "leaves": base64.b64encode(b"".join(leaves)).decode(), "batches": {}, "devices": {}}
    path.parent.mkdir(parents=True, exist_ok=True)
    os.close(os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600))
    key = KeyFile(path, data)
    key.set_next(0)
    print(f"{path}: {left(key)}", file=sys.stderr)


def export(args):
    with open_key(args.key) as key:
        key.require_record()
        print(key_line(key.public(), max(key.next, key.recorded())))


def sign(args):
    args.to, args.source = callsign(args.to), callsign(args.source)
    commands = join_commands(args.commands)
    with open_key(args.key) as key:
        # The callsign only addresses the messages. The ID is what is signed.
        device = args.device or key.data["devices"].get(args.to)
        if not device:
            raise Stop(f"Give the ID of {args.to} once with --device. The web page of the device shows it")
        expiry = 0 if args.no_expiry else int(time.time()) // 3600 + args.valid + 1  # In hours, rounded up.
        until = "valid until " + time.strftime("%Y-%m-%d %H:%M", time.localtime(expiry * 3600)) if expiry else "never expires"
        print(f"Sign for {args.to}, device {device}, sent by {args.source}, {until}, to run in this order:",
              file=sys.stderr)
        for command in commands.split(SEPARATOR):
            print(f"    {command}", file=sys.stderr)
        if not expiry:
            print("WARNING: this batch never expires. If it does not arrive, whoever recorded it can send it at any later time.\n"
                  "To prevent that, sign and send a new batch with only AT.", file=sys.stderr)
        trial = is_trial(commands.split(SEPARATOR))
        if trial:
            print("This can cut the connection. The device takes the old settings back after 10 minutes, unless you confirm.",
                  file=sys.stderr)
        ask(f"This uses 1 of {key.total - key.next} signatures. Sign? [y/N] ", "y", args.yes)
        key.data["devices"][args.to] = device
        # Only this file has the secret until the owner confirms the trial.
        secret = base32(secrets.randbits(5 * SECRET_CHARS), SECRET_CHARS) if trial else None
        batch = {"to": args.to, "from": args.source, "secret": secret}
        q = key.take_index(batch)  # On disk before the signature exists.
        if trial:
            commands = trial_start(secret_hash(key.key_id, device, q, secret)) + commands
        message = signed_text(device, args.source, q, expiry, commands)
        short = sign_message(key.key_id, key.seed, key.nodes, q, secrets.token_bytes(N), message)
        if not verify_message(key.public(), q, short, message):
            raise Stop(f"The new signature is wrong, so it is not shown. Is {key.path} damaged?")
        parts = make_parts(q, expiry, commands, short)
        # The same signature cannot be made again, so keep it for "resend".
        batch["parts"] = parts
        key.save()
        print(f"Batch {index_text(q)} from {args.source} to {args.to} (device {device}): {len(parts)} messages. {left(key)}",
              file=sys.stderr)
        if trial:
            count = len(args.commands)
            print(f"The device answers twice: TRIAL with the old settings, then {count}/{count} with the new ones. ONLY when you have\n"
                  f"heard the device itself with the new ones, run: confirm --key {key.path} {index_text(q)}", file=sys.stderr)
        show(parts, parts, args)


def resend(args):
    with open_key(args.key) as key:
        batch = key.data["batches"].get(args.batch)
    if not batch or "parts" not in batch:
        raise Stop(f"Batch {args.batch} is not stored. Sign the commands again.")
    parts = batch["parts"]
    wanted = args.parts or "".join(parts)
    unknown = [c for c in wanted if c not in parts]
    if unknown:
        raise Stop(f"Batch {args.batch} has no part {' '.join(unknown)}. Its parts are {''.join(parts)}")
    args.to, args.source = batch["to"], batch["from"]
    show(parts, wanted, args)


def confirm(args):
    with open_key(args.key) as key:
        batch = key.data["batches"].get(args.batch)
    if not batch or not batch.get("secret"):
        raise Stop(f"Batch {args.batch} is not a trial, or not one of the last 8 batches")
    print(f"This makes the settings of batch {args.batch} permanent on {batch['to']}. Send it ONLY if you have heard the\n"
          "device itself since it changed them, for example its beacon. Anybody can fake its answer. If you do not hear it,\n"
          "do nothing: the old settings come back 10 minutes after the change. You can send this message again until the device answers CONFIRMED.", file=sys.stderr)
    ask(f"Have you heard {batch['to']} itself with the new settings? [y/N] ", "y", args.yes)
    args.to, args.source = batch["to"], batch["from"]
    show({"!": f"#{args.batch}!{batch['secret']}"}, "!", args)


def status(args):
    with open_key(args.key) as key:
        print(f"Key {key.data['id'][:8]}: {left(key)} Next batch: {key.next} ({index_text(key.next)}).")
        if key.recorded() is None:
            print("WARNING: this computer has no record of this key, so it cannot sign with it. See: takeover --help")
        elif key.recorded() > key.next:
            print(f"WARNING: indexes below {key.recorded()} are used. This file is from a backup. "
                  f"Run: skip --key {key.path} {key.recorded()}")


def skip(args):
    with open_key(args.key) as key:
        key.require_record()
        floor = max(key.next, key.recorded())
        if not floor <= args.index <= key.total:
            raise Stop(f"The next index can only go up, from {floor} to {key.total}")
        key.set_next(args.index)
        print(left(key))


def takeover(args):
    with open_key(args.key) as key:
        if key.recorded() is not None:
            raise Stop("This computer already signs with this key")
        # The file may be older than the last signature of the other computer.
        # A quarter of the key is more than anybody signs without noticing.
        index = max(key.next, args.last + 1) + key.total // 4
        if index >= key.total:
            raise Stop("Not enough signatures are left to move this key safely. Make a new key and upload it.")
        print(f"Key {key.data['id'][:8]} moves to this computer. Indexes below {index} will never be used here.\n"
              "If the old computer signs with it again, or signed with a higher index, others can forge commands.\n"
              "Delete the key file there first.", file=sys.stderr)
        ask("Type MOVE to go on: ", "MOVE", args.yes)
        key.set_next(index)
        print(left(key))


def ask(question, answer, already):
    if already:
        return
    if not sys.stdin.isatty():
        raise Stop("Nobody can confirm this. Use --yes in a script.")
    print(question, end="", file=sys.stderr, flush=True)
    if sys.stdin.readline().strip().lower() != answer.lower():
        raise Stop("Nothing was done")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    actions = parser.add_subparsers(dest="action", required=True)

    def action(function, text):
        entry = actions.add_parser(function.__name__, help=text, description=text)
        entry.set_defaults(run=function)
        entry.add_argument("--key", required=True, help="private key file")
        return entry

    entry = action(keygen, "make a new key")
    entry.add_argument("--height", type=int, choices=sorted(LMS_TYPES), default=10,
                       help="10: 1024 signatures of 18 messages, 5: 32 of 16 (default 10)")
    action(export, "print the public key for the device")
    entry = action(sign, "sign commands and print the messages")
    entry.add_argument("--from", dest="source", required=True, help="callsign that will send the messages")
    entry.add_argument("--to", required=True, help="message callsign of the device")
    entry.add_argument("--device", type=device_id, metavar="ID",
                       help="12 characters that identify the device. Needed once for each callsign")
    expiry = entry.add_mutually_exclusive_group()
    expiry.add_argument("--valid", type=int, choices=range(1, 24 * 365 + 1), default=24, metavar="HOURS",
                        help="the device does not run the batch later than this, or without a clock (default 24)")
    expiry.add_argument("--no-expiry", action="store_true",
                        help="only for a device that has no clock: the batch stays valid until a later one has run")
    entry.add_argument("--yes", action="store_true", help="do not ask before signing, for use in scripts")
    entry.add_argument("commands", nargs="+", metavar="COMMAND")
    entry.add_argument("--tnc2", action="store_true", help="print whole packets, not only the message text")
    entry = action(resend, "print messages of a batch again, without a new signature")
    entry.add_argument("batch", help="the 3 characters after the '#'")
    entry.add_argument("parts", nargs="?", help="letters the device asked for (default: all)")
    entry.add_argument("--tnc2", action="store_true", help="print whole packets, not only the message text")
    entry = action(confirm, "print the message that keeps the settings of a trial, as often as you like")
    entry.add_argument("batch", help="the 3 characters after the '#'")
    entry.add_argument("--yes", action="store_true", help="do not ask, for use in scripts")
    entry.add_argument("--tnc2", action="store_true", help="print a whole packet, not only the message text")
    action(status, "show how many signatures are left")
    entry = action(skip, "mark all indexes below INDEX as used, for example after restoring a backup")
    entry.add_argument("index", type=int, metavar="INDEX")
    entry = action(takeover, "move a key to this computer, when the old one will NEVER sign with it again")
    entry.add_argument("--last", type=index_value, required=True, metavar="BATCH",
                       help="the last batch number you signed, or that the web page of the device shows: 3 characters")
    entry.add_argument("--yes", action="store_true", help="do not ask")
    args = parser.parse_args(argv)
    try:
        args.run(args)
    except (Stop, OSError, argparse.ArgumentTypeError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
