# neatvi on trinix

Upstream: https://github.com/aligrudi/neatvi, commit dd42d81
(2026-11-14). ISC license (the notice is at the top of vi.c). Installed
as /bin/vi. Upstream's README describes the editor; configuration goes
in `~/.neatvi` or `$EXINIT`.

Changes to upstream files, marked `__trivm__` (the machine: code
points in char) or `__trinix__` (the OS: cursor keys, no AF_UNIX):

- uc.c, regex.c, led.c, conf.c: a trinix char holds a whole Unicode
  codepoint (a 9-trit tryte), so text in memory is not UTF-8. Every
  character is one char, the decoders are the identity, and keymaps
  (256-entry tables) are skipped for codepoints above 255. The same
  holds for the other tables indexed by a character: conf.c's
  `mapch_map` (indexing it with U+200C wrote past it into the heap and
  crashed vi at exit; found with a core dump and tdb) and reg.c's
  registers.
- led.c, lbuf.c: `memset(p, 0xff, n * sizeof(int))` sets ints to -1
  only on a binary machine (on trivm a tryte of 255 is just 255); the
  trinix build uses loops.
- vi.c: the cursor keys (arrows, Home/End, PgUp/PgDn, Del) are mapped
  to the vi commands they stand for (k j l h 0 $ ^B ^F x); upstream
  only skips their escape sequences. In insert mode an arrow ends the
  insert and then moves, as in classic vi.
- cmd.c: `cmd_unix` (talking to a Unix-domain socket, for the language
  server client) returns NULL: trinix has no sockets yet.

Porting note: trc gives each string literal its own copy, so code must
not compare pointers into two equal literals (the host compiler merges
them; C leaves it unspecified).

Not built: stag (a tag generator; not needed by vi).
