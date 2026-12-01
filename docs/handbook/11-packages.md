# Packages

The base system (chapter 9) is one piece with one version. Everything
else comes as packages, which `pkg` installs into /pkg, never into
/bin, and removes again without leaving anything behind.

## Using pkg

    pkg list                    # what is installed (the disk comes with kilo and screen)
    pkg update                  # fetch the list of packages for this release
    pkg search                  # all of them; pkg search WORD: those with WORD
    pkg info fortune            # one package: version, license, size
    pkg install fortune hello   # with whatever they depend on
    fortune                     # a package's program, from /pkg/bin
    pkg install lua             # Lua 5.4: lua FILE, or lua alone for a prompt
    pkg remove hello
    pkg upgrade                 # newer versions of what is installed
    pkg autoremove              # dependencies nothing needs any more
    pkg gc                      # leftovers and the download cache

Installing and removing need root (`su`, chapter 4).

## Where things go

| path | what |
|---|---|
| /pkg/bin | the installed packages' programs (on PATH, after the base's) |
| /pkg/share | their data |
| /pkg/store | the packages themselves, one directory per version |
| /pkg/db/pkg.sqlite | what pkg knows: the package lists and what is installed (an SQLite database; `sqlite3` reads it) |
| /etc/pkg.conf | the mirrors, one `mirror URL` line each |
| /var/cache/pkg | downloaded files (safe to delete) |

## Releases

Packages belong to a release of the base, as in Ubuntu: the packages
for 0.1 are built for the 0.1 base, and updates to them come in 0.1's
list. `cat /usr/lib/os-release` shows the release. After the base moves
to a new release (chapter 9), `pkg update` and `pkg upgrade` install
the new release's versions of the same packages; the old ones stay, so
if the system falls back to the old base, its packages are still there
(init points /pkg/bin at the right ones at every boot).

## Trust

Every list a mirror serves is signed, and pkg checks the signature
against the keys in /usr/share/pkg/keys before it believes a word of
it; every package file is checked against the hash in that list, and
every file in it against the hash in its manifest. A mirror can be
slow or old, but not lie: a changed list or file is refused, and an
older list than the one pkg already has is not taken.

## The mirror

The packages come from mirror.trinixos.com. Until it is online,
`./trinix.sh` plays it: it serves the packages built on the host
(out/mirror, `make mirror`) while trinix runs, and the disk's
/etc/hosts sends the name to the host.

How packages are made, published and updated is in docs/PKG.md.
