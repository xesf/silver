# silver

A C99 reimplementation of Silver (Spiral House, 1999), built like
`../sanitarium` and `../dke`. Read README.md, docs/roadmap.md,
docs/reverse.md and docs/formats.md first.

## Rules

- C99 only (`-std=c99 -pedantic`), no third party code, no SDL. A
  backend in `src/platforms/` uses only its system's libraries. Use
  `SLV_STATIC_ASSERT`, not `_Static_assert`.
- Reverse from `decomp/silver_unpacked.exe` in IDA Free through ida-mcp.
  Read the assembly (`disasm`, `xrefs_to`, `callgraph`) first; the cloud
  `decompile` is rate limited, so keep it for long or hard routines.
  Give the names you find in IDA too (`rename`), and list them in
  docs/reverse.md.
- Start from `WinMain` (`0x00419E10`). Every Windows call goes through
  `winapi_thunk`: tell the API from its arguments. Code is Watcom:
  arguments in `eax`, `edx`, `ebx`, `ecx`.
- No copy protection work: never reverse, reimplement or bypass it. The
  engine reads the player's own files from data/ and checks for no CD.
- Above each reimplemented routine: `/* silver.exe 0x<ADDR> <IDA name> */`.
  Names are `module_function` in snake case.
- Read data with `rd_u16` / `rd_u32` from `silver.h`, never by casting
  to a struct. Every format gets a check over all the data (`make
  check`), and docs/formats.md says what was checked.
- The engine sees only actions (`input.h`), never keys or pad buttons.
  Every feature must work with a gamepad or touch, with no emulated
  pointer (docs/controls.md).
- The frame is 480 lines high, its width from the output (4:3 default for
  now, 16:10, 16:9); the toggle switches the view between wide and 4:3 with
  bars, never the output. Fixed 640 x 480 screens draw at
  `g_screen.fixed_x`. Extension art holds only new pixels and ships
  apart (docs/widescreen.md).
- `data/` and `decomp/` are never committed or published: no game data
  and no part of the original program in the repository.
- No bare numbers for ids, flags and offsets: name them next to their
  owner. Name by game meaning, else the original's name, else the number
  and a comment; never guess. Large coordinate tables stay numeric.

## Check

```sh
make && make check && make shots   # no warnings; all scenes and banks load
```
