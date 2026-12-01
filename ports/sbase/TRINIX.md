# sbase on trinix

Upstream: https://git.suckless.org/sbase, commit c546c3a (2026-05-25),
MIT license (LICENSE). Built by trc with os/include and the trinix libc.

Changes to upstream files, marked `__trivm__` (the ternary machine: a
char is a code point, tryte files) or `__trinix__` (the OS: rev.c's
test, tar.c's pipe reads and compressor wait):

- libutf/rune.c: a trinix char is a whole codepoint, so UTF-8 encoding
  and decoding is the identity (one char = one rune).

- rev.c: upstream's UTF-8 start test is inverted, so plain ASCII
  lines came out unreversed; the trinix build uses the corrected test.

- tar.c: eread() reads until a block is whole; from a pipe
  (`tar xzf` runs `gzip -cd` into one) a block can arrive in pieces.
  `tar czf`/`cjf` waits for the compressor before it exits, so the
  archive is complete when tar returns.

- libutil/crypt.c (md5sum, sha1sum, sha256sum, ...): the sums are over
  the byte view of the file (<tbytes.h>), so a text file sums as its
  UTF-8 does on a binary machine.

Not built: getconf (needs a generated getconf.h), tftp (no network yet).
