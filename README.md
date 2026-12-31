# Cleaner

A SourceMod extension that hides unwanted lines from the server console and log
output (spam that is harmless but never useful), using **regular expressions**.

Fork of [accelerator74/Cleaner](https://github.com/accelerator74/Cleaner) with the regex
filtering from [CleanerCS2](https://github.com/Source2ZE/CleanerCS2). Matching uses
[Google RE2](https://github.com/google/re2), which runs in linear time, so a bad pattern
can't hang the server.

## Configuration

`addons/sourcemod/configs/cleaner.cfg`: one regex per line.

```
// comments and empty lines are ignored
.*DataTable warning.*
.*SurvivorBot.*was too far away and was forcibly relocated.*
(?i).*soundemitter.*
```

- A line is hidden only if the **whole** console line matches, so wrap the text in `.*`.
  Console lines end with `\n`, so end patterns with `.*` too.
- Case-sensitive unless you add `(?i)`. Escape literal metacharacters: `\[ \] \( \) \.`
- Invalid patterns are reported with their line number and skipped.

## Commands

| Command | Description |
|---|---|
| `sm cleaner reload` | Reload `cleaner.cfg` (the old patterns stay active if the file can't be read) |
| `sm cleaner list` | Show active patterns and how many lines each has hidden |

## Migrating from 1.x

1.x matched plain substrings. Convert each line by escaping metacharacters and wrapping
it in `.*`:

```
python3 -c "import re,sys;[print('.*'+re.escape(l.rstrip('\r\n'))+'.*') for l in sys.stdin if l.strip()]" < old.cfg > cleaner.cfg
```

## Building

Requires SourceMod, Metamod:Source, [AMBuild](https://github.com/alliedmodders/ambuild),
the HL2SDK for your game and its [manifests](https://github.com/alliedmodders/hl2sdk-manifests).
RE2 is a git submodule in `third_party/re2` and is built automatically, so clone with
`--recurse-submodules` (or run `git submodule update --init` in an existing clone).

```
mkdir build && cd build
CC=clang CXX=clang++ python3 ../configure.py --sm-path="$SM_PATH" --mms-path="$MMS_PATH" \
  --hl2sdk-root="$HL2SDK_ROOT" --hl2sdk-manifest-path="$HL2SDK_MANIFESTS" \
  --targets=x86 --sdks=l4d2 --enable-optimize
ambuild $(nproc)
```

The filter itself has a standalone test, see `tests/regex_filter_test.cpp`.

## Status

Built and running on Linux x86 with Left 4 Dead 2. Other games and Windows still use the
original signatures but are untested with the regex changes.

## License

GPLv3. RE2 (`third_party/re2`) is BSD-3-Clause, see its `LICENSE`.
