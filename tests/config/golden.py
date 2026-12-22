#!/usr/bin/env python3
"""Compares the factory settings and the settings file of every board with golden files.

Usage: golden.py [--record | --hashes] DIR
DIR has one program per board, built from golden.cpp. --hashes prints where the values
land in memory, to compare two versions of the code that have the same config.h.

expected-factory.txt  the factory settings, and what a reset of a running device keeps
expected-file.txt     order and size of the values in a file, and what a load makes of
                      a missing or a wrong value
expected-old.txt      what changes when a file from old/ is loaded
old/                  one T-Beam 1W as each of these versions has saved it: made by the
                      config.cpp of e29323c, 43a95a5, 1ff9070, aa6ad92 and 89c3349

A line without <boards> holds for all of them.
"""
import difflib
import json
import pathlib
import subprocess
import sys
import zlib

HERE = pathlib.Path(__file__).parent
# Numbers stay as they are written.
DECODER = json.JSONDecoder(parse_int=lambda text: Number(text), parse_float=lambda text: Number(text))
# What a file can have in the place of a value. None leaves the key out.
INPUTS = [None, "null", "-1", "200", "40000", "3000000000", "0.5", "true", '"7"', '"text"', "[]"]


class Number(str):
    pass


def text_of(value):
    if isinstance(value, Number):
        return str(value)
    if isinstance(value, list):
        return "[" + ",".join(map(text_of, value)) + "]"
    return json.dumps(value, ensure_ascii=False)


def file_of(values):
    """The bytes of a file. A value of None is left out, in a list it is null."""
    parts = []
    for key, value in values.items():
        if isinstance(value, list):
            if any(item is not None for item in value):
                parts.append(f'"{key}":[' + ",".join(item or "null" for item in value) + "]")
        elif value is not None:
            parts.append(f'"{key}":{value}')
    return "{" + ",".join(parts) + "}"


def every(settings, value_of):
    """The same keys with other values. value_of gets a number and the old value.

    The number belongs to the key, so that a new key does not change the other ones.
    """
    return {key: [value_of(zlib.crc32(f"{key} {index}".encode()), item) for index, item in enumerate(value)]
            if isinstance(value, list) else value_of(zlib.crc32(key.encode()), value) for key, value in settings.items()}


class Board:
    def __init__(self, path):
        self.name = path.name
        self.path = path
        self.hashes = []

    def run(self, *commands):
        done = subprocess.run([self.path], input="\n".join(commands) + "\n", capture_output=True, text=True, check=True)
        results = []
        for line in done.stdout.splitlines():
            file, converted, hashed, speed, comment = line.split("\t")
            self.hashes.append(hashed)
            settings = DECODER.decode(file)
            assert file_of({key: [text_of(item) for item in value] if isinstance(value, list) else text_of(value)
                            for key, value in settings.items()}) == file, self.name
            results.append((file, settings, converted == "1", f"trk_lspeed {speed}, tlm0_comment {json.dumps(comment)}"))
        assert len(results) == len(commands), self.name
        return results

    def distinct(self, settings):
        """A file in which each value is another one, as large as its member can hold."""
        chosen = every(settings, lambda number, old: None)
        for value_of in (lambda number: f"{70000 + number % 30000}.5", lambda number: str(70000 + number % 900000),
                         lambda number: str(300 + number % 60000), lambda number: str(number % 100 + 1)):
            wanted = every(settings, lambda number, old: value_of(number) if isinstance(old, Number) else None)
            (_, got, _, _), = self.run(file_of({"sensorUnits": "1", "msgEnable": "true", **wanted}))
            for key, value in wanted.items():
                if isinstance(value, list):
                    chosen[key] = [old or (new if new == str(item) else None)
                                   for old, new, item in zip(chosen[key], value, got[key])]
                elif not chosen[key] and value == str(got[key]):
                    chosen[key] = value

        def fill(number, old):
            if isinstance(old, bool):
                return "true"
            return "1" if isinstance(old, Number) else json.dumps(f"{number % 10000}." * 40)

        filler = every(settings, fill)
        for key, value in chosen.items():
            chosen[key] = [a or b for a, b in zip(value, filler[key])] if isinstance(value, list) else value or filler[key]
        chosen["sensorUnits"] = "1"
        chosen["cmdByMessage"] = '"signed"'
        return file_of(chosen)


def factory(board):
    (_, _, _, fresh), (file, settings, _, members) = board.run("fresh", "factory")
    yield f"after a start: {fresh}"
    yield f"not in the file: {members}"
    yield f"{len(file)} bytes"
    for key, value in settings.items():
        yield f"{key} {text_of(value)}"
    # A reset while the device runs starts from other settings.
    full = board.distinct(settings)
    _, (_, after, _, members_after) = board.run(full, "factory")
    for key, value in after.items():
        if value != settings[key]:
            yield f"kept by a reset: {key}"
    if members != members_after:
        yield f"kept by a reset: {members_after}"


def rows_of(name, rows):
    """One line for all items of a list that behave alike."""
    if len(rows) == 1:
        return [f"{name} {rows[0]}"]
    for period in (1, 3, 11, len(rows)):
        if all(row == rows[index % period] for index, row in enumerate(rows)):
            return [f"{name}[{'*' if period == 1 else index}] {rows[index]}" for index in range(period)]


def stored(board):
    (_, settings, _, _), = board.run("fresh")
    full = board.distinct(settings)
    (file, values, _, _), (again, _, _, _), (over, _, _, _), (empty, _, _, _) = board.run(full, full, "+{}", "{}")
    yield f"keys: {' '.join(values)}"
    for key, value in values.items():
        yield f"largest: {key} {text_of(value)}"
    (saved_again, _, _, _), = board.run(file)
    assert file == again == saved_again, board.name
    if over != empty:
        before, after = DECODER.decode(over), DECODER.decode(empty)
        for key in before:
            if before[key] != after[key]:
                yield f"kept if the file lacks it: {key} {text_of(before[key])}"

    results = board.run(*(file_of(every(settings, lambda number, old: value)) for value in INPUTS))
    yield f"input: {' | '.join(value or 'missing' for value in INPUTS)}"
    for key, value in settings.items():
        columns = [result[1][key] if isinstance(value, list) else [result[1][key]] for result in results]
        for line in rows_of(key, [" | ".join(map(text_of, row)) for row in zip(*columns)]):
            yield f"input: {line}"

    # Each value in turn, so that no two of them can change places.
    for bit in range(32):
        def value_of(number, old):
            on = number >> bit & 1
            return json.dumps(str(on)) if isinstance(old, str) and not isinstance(old, Number) else \
                json.dumps(bool(on)) if isinstance(old, bool) else str(on)
        board.run(file_of({**every(settings, value_of), "sensorUnits": "1"}))


def old_files(board):
    for path in sorted((HERE / "old").glob("*.json")):
        file = path.read_text().strip()
        before = DECODER.decode(file)
        (_, after, converted, _), = board.run(file)
        yield f"{path.stem}: {'converted' if converted else 'not converted'}"
        for key, value in after.items():
            if key not in before:
                yield f"{path.stem}: {key} is new: {text_of(value)}"
            elif value != before[key]:
                yield f"{path.stem}: {key} {text_of(before[key])} becomes {text_of(value)}"
        for key in before:
            if key not in after:
                yield f"{path.stem}: {key} is dropped"


def merged(boards, lines_of):
    """The lines of all boards, each once, with the boards that have it unless all do."""
    owners = {}
    for board in boards:
        for line in lines_of(board):
            owners.setdefault(line, []).append(board.name)
    subject = {}
    for line, names in owners.items():
        # Next to the line of another board about the same key.
        subject.setdefault(line.rsplit(": ", 1)[0] + line.rsplit(": ", 1)[-1].split(" ")[0], []).append((line, names))
    for group in subject.values():
        for line, names in group:
            others = [board.name for board in boards if board.name not in names]
            if not others:
                yield line
            elif len(others) < len(names):
                yield f"{line}    <not {' '.join(others)}>"
            else:
                yield f"{line}    <{' '.join(names)}>"


def main():
    options, (directory,) = sys.argv[1:-1], sys.argv[-1:]
    boards = [Board(path) for path in sorted(pathlib.Path(directory).iterdir())]
    assert len(boards) >= 24
    failed = False
    for name, lines_of in (("factory", factory), ("file", stored), ("old", old_files)):
        path = HERE / f"expected-{name}.txt"
        text = "".join(line + "\n" for line in merged(boards, lines_of))
        if "--hashes" in options:
            continue
        if "--record" in options:
            path.write_text(text)
        expected = path.read_text() if path.exists() else ""
        if text != expected:
            failed = True
            sys.stdout.writelines(difflib.unified_diff(expected.splitlines(True), text.splitlines(True), path.name, "now"))
    if "--hashes" in options:
        for board in boards:
            print(board.name, *board.hashes)
    elif failed:
        sys.exit("The settings are not as recorded")
    else:
        print(f"Factory settings, file and older files of {len(boards)} boards as recorded")


main()
