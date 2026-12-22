"""The key file of tools/signed_at.py must never let an index be used twice."""
import contextlib
import fcntl
import hashlib
import io
import json
import os
import re
import shutil
import sys
import tempfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import signed_at as tool  # noqa: E402


def run(*args):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = tool.main([str(a) for a in args])
    return code, out.getvalue(), err.getvalue()


def stopped(text, *args):
    code, out, err = run(*args)
    assert code == 1 and not out and text in err, (args, code, out, err)


with tempfile.TemporaryDirectory() as folder:
    os.environ["XDG_STATE_HOME"] = folder + "/state"
    key = Path(folder) / "my.key"
    sign = ["sign", "--yes", "--key", key, "--from", "n0call", "--to", "N0CALL-10"]
    device = ["--device", "a1b2c3d4e5f6"]
    os.umask(0)  # The mode must not depend on it.
    assert run("keygen", "--key", key, "--height", 5)[0] == 0
    assert key.stat().st_mode & 0o777 == 0o600
    stopped("never overwritten", "keygen", "--key", key)
    backup = Path(folder) / "backup"
    shutil.copy2(key, backup)

    # The device must be known by its ID. The script remembers it for the callsign.
    stopped("--device", *sign, "AT")
    assert json.loads(key.read_text())["next"] == 0

    # It shows what it is about to sign, and signs only after a "y".
    class Terminal(io.StringIO):
        def isatty(self):
            return True

    ask = ["sign", *sign[2:], *device, "AT+DIGI_EN=1", "AT"]
    stopped("Use --yes", *ask)
    for answer in ("", "\n", "n\n", "maybe\n"):
        with mock.patch.object(sys, "stdin", Terminal(answer)):
            code, out, err = run(*ask)
        assert code == 1 and not out and "device A1B2C3D4E5F6" in err and "\n    AT+DIGI_EN=1\n    AT\n" in err
    assert json.loads(key.read_text())["next"] == 0 and not json.loads(key.read_text())["devices"]

    # The hour of expiry, rounded up.
    with mock.patch.object(tool.time, "time", lambda: 1800000000), mock.patch.object(sys, "stdin", Terminal("n\n")):
        assert "valid until 2027-01-1" in run(*ask, "--valid", 2)[2]
    with mock.patch.object(sys, "stdin", Terminal("n\n")):
        note = run(*ask, "--no-expiry")[2]
        assert "WARNING" in note and "never expires" in note and "valid until" not in note
    head = tool.make_parts(0, 500003, "AT", b"")["z"]
    checksum = int(hashlib.sha256(b"F893AT").hexdigest()[:8], 16) >> 2
    assert head[:9] == "#0000F893" and head[15:] == "AT" and int("F893", 32) == 500003 and int(head[9:15], 32) == checksum

    # The new index is on disk before the signature is made.
    order = []
    real_sign, real_write = tool.sign_message, tool.write_durably

    def spy_sign(*args):
        order.append("sign")
        assert '"next": 1' in key.read_text()
        return real_sign(*args)

    def spy_write(path, text):
        order.append("write")
        real_write(path, text)

    with mock.patch.object(tool, "sign_message", spy_sign), mock.patch.object(tool, "write_durably", spy_write):
        code, first, note = run(*sign, *device, "AT")
    assert code == 0 and order == ["write", "write", "sign", "write"] and "31 of 32" in note
    assert key.stat().st_mode & 0o777 == 0o600 and len(first.splitlines()) == 17
    assert re.match("#0000[0-9A-V]{10}AT\n", first)

    # A failure at any write leaves no signature, and never gives an index back.
    for fail_at in range(3):
        calls = []

        def failing(path, text):
            calls.append(path)
            if len(calls) == fail_at + 1:
                raise OSError("disk full")
            real_write(path, text)

        with mock.patch.object(tool, "write_durably", failing):
            stopped("disk full", *sign, "AT")
    code, second, _ = run(*sign, "AT")
    assert code == 0 and re.match("#0030[0-9A-V]{10}AT\n", second)  # The first failure came before the index was taken.

    # A restored backup.
    used = int(second[1:4], 32) + 1
    current = key.read_bytes()
    shutil.copy2(backup, key)
    stopped("backup", *sign, *device, "AT")
    assert "WARNING" in run("status", "--key", key)[1]
    assert f":{used}:" in run("export", "--key", key)[1]  # A device must not accept the old ones either.
    stopped("only go up", "skip", "--key", key, used - 1)
    assert run("skip", "--key", key, used)[0] == 0
    assert run(*sign, *device, "AT")[1].startswith("#" + tool.index_text(used))
    key.write_bytes(current)
    key.chmod(0o600)
    assert run("skip", "--key", key, used + 1)[0] == 0

    # Two programs at once, and a file others can read.
    copy = Path(folder) / "copy.key"
    shutil.copy2(key, copy)
    lock = tool.state_folder() / (json.loads(key.read_text())["id"] + ".lock")
    with open(lock) as other:
        fcntl.flock(other, fcntl.LOCK_EX)
        stopped("Another program", *sign, "AT")
        stopped("Another program", "sign", "--yes", "--key", copy, "--from", "N0CALL", "--to", "N0CALL-10", "AT")
    copy.unlink()
    key.chmod(0o640)
    stopped("chmod 600", *sign, "AT")
    key.chmod(0o600)

    # Parts again, without a new index.
    before = run("status", "--key", key)[1]
    batch = second[1:4]
    assert run("resend", "--key", key, batch)[1] == second
    lines = second.splitlines()
    assert run("resend", "--key", key, batch, "zBP")[1].splitlines() == [lines[0], lines[2], lines[16]]
    stopped("no part Q", "resend", "--key", key, batch, "AQ")
    stopped("not stored", "resend", "--key", key, "00V")
    assert run("resend", "--key", key, batch, "z", "--tnc2")[1] == f"N0CALL>APE32L::N0CALL-10:{lines[0]}\n"

    # Bad input does not use up an index.
    for text, command in (("does not take", 'AT+HTTP_PASSWORD="x"'), ("does not take", "AT+LOGREAD=trk,1"),
                          ("does not take", "AT+AT_CMD_MSG=1"), ("does not take", "AT+CONFIRM=000"), ("does not take", "AT+TRIAL=" + "0" * 39),
                          ("cannot carry", "AT+TITLE=a{b"), ("cannot carry", "AT+TITLE=a^b"), ("start with AT", "hello"),
                          ("plain ASCII", "AT+TITLE=\u0e01"), ("holds 238", "AT+TITLE=" + "x" * 240),
                          ("spaces", "AT+TITLE=" + " " * 150 + "x")):
        stopped(text, *sign, command)
    stopped("last command", *sign, "AT+RESET", "AT")
    for later in ("AT+DIGI_BCN=1", "AT+DIGI_EN?", "AT", "AT+SAVECONFIG"):
        stopped("after all other", *sign, "AT+DIGI_EN=1", "AT+SAVECONFIG", later)
    stopped("on trial", *sign, "AT+RF_FREQ=433.775", "AT+SAVECONFIG")
    stopped("holds 189 if it needs a trial", *sign, "AT+RF_FREQ=433.775", "AT+TITLE=" + "x" * 162)
    stopped("not a callsign", "sign", "--yes", "--key", key, "--from", "n0call", "--to", "N0CALL-100", "AT")
    assert run("status", "--key", key)[1] == before

    # Another computer, or another user: no record means no signature.
    here = os.environ["XDG_STATE_HOME"]
    os.environ["XDG_STATE_HOME"] = folder + "/elsewhere"
    second_copy = Path(folder) / "second.key"
    shutil.copy2(key, second_copy)
    other_sign = ["sign", "--yes", "--key", second_copy, "--from", "N0CALL", "--to", "N0CALL-10"]
    stopped("no record", *other_sign, "AT")
    stopped("no record", "export", "--key", second_copy)
    stopped("no record", "skip", "--key", second_copy, 20)
    assert "WARNING" in run("status", "--key", second_copy)[1]
    # A real move skips a quarter of the key, and says what it means.
    took = tool.index_value(before.split("(")[1][:3])
    with mock.patch.object(sys, "stdin", io.StringIO("MOVE\n")):
        stopped("--yes", "takeover", "--key", second_copy, "--last", tool.index_text(took - 1))
    code, _, note = run("takeover", "--key", second_copy, "--last", tool.index_text(took + 2), "--yes")
    assert code == 0 and "forge" in note
    assert run(*other_sign, "AT")[1].startswith("#" + tool.index_text(took + 3 + 8))
    stopped("already", "takeover", "--key", second_copy, "--last", "000", "--yes")
    os.environ["XDG_STATE_HOME"] = here
    os.environ["XDG_STATE_HOME"] = folder + "/third"
    stopped("Not enough", "takeover", "--key", second_copy, "--last", "00O", "--yes")
    os.environ["XDG_STATE_HOME"] = here

    # A trial: the secret gets to disk with the index, before the signature, and only "confirm" shows it.
    known = []

    def spy_trial(*args):
        stored = json.loads(key.read_text())
        known.append(stored["batches"][tool.index_text(stored["next"] - 1)]["secret"])
        return real_sign(*args)

    with mock.patch.object(tool, "sign_message", spy_trial):
        code, trial, note = run(*sign, "AT+RF_FREQ=433.775")
        assert code == 0 and run(*sign, "AT+RF_FREQ=433.775")[0] == 0
    batch, secret = trial[1:4], known[0]
    assert re.fullmatch("[0-9A-V]{32}", secret) and secret != known[1]
    assert "10 minutes" in note and "ONLY" in note and f"confirm --key {key} {batch}" in note and secret not in trial + note
    stored = json.loads(key.read_text())
    text = f"ESP32APRS confirm trial 3\n{stored['id']}\nA1B2C3D4E5F6\n{int(batch, 32)}\n{secret}"
    expected = int(hashlib.sha256(text.encode()).hexdigest()[:48], 16)
    signed = "".join(line[5:] for line in trial.splitlines()[:2])[10:]
    assert int(re.fullmatch(r"AT\+TRIAL=([0-9A-V]{39})\^AT\+RF_FREQ=433.775", signed)[1], 32) == expected
    stopped("Use --yes", "confirm", "--key", key, batch)
    with mock.patch.object(sys, "stdin", Terminal("n\n")):
        stopped("Nothing was done", "confirm", "--key", key, batch)
    for _ in range(2):
        code, line, note = run("confirm", "--yes", "--key", key, batch)
        assert code == 0 and line == f"#{batch}!{secret}\n" and "ONLY if you have heard" in note
    assert run("confirm", "--yes", "--key", key, batch, "--tnc2")[1] == f"N0CALL>APE32L::N0CALL-10:{line}"
    assert run("resend", "--key", key, batch)[1] == trial
    assert run(*sign, "AT")[0] == 0
    stopped("not a trial", "confirm", "--yes", "--key", key, tool.index_text(int(batch, 32) + 2))
    stopped("not a trial", "confirm", "--yes", "--key", key, "00V")

    # The last signature of the key.
    assert run("skip", "--key", key, 31)[0] == 0
    assert "0 of 32" in run(*sign, "AT")[2]
    stopped("no signatures left", *sign, "AT")
    key.write_text("{}")
    stopped("not a key file", "status", "--key", key)
print("Signing script passed")
