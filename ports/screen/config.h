/* config.h - the trinix build of GNU screen 4.9.1 (ports/screen, see
 * TRINIX.md). Hand-written: the feature set trinix's kernel and libc
 * have. POSIX termios and job control, openpty (pty.h), unix stream
 * sockets, no utmp, no multiuser, no fd passing (the attacher's tty is
 * opened by name). */
#define __STDC__ 1            /* trc does not predefine it; screen's os.h wants it */
#define POSIX 1
#define _POSIX_SOURCE 1
#define STDC_HEADERS 1
#define SIGVOID 1
#define USEVARARGS 1

#define HAVE_DIRENT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STDINT_H 1
#define HAVE_STDIO_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_STRINGS_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_SYS_WAIT_H 1

#define HAVE_FCHMOD 1
#define HAVE_FCHOWN 1
#define HAVE_GETCWD 1
#define HAVE_LSTAT 1
#define HAVE_OPENPTY 1
#define HAVE_RENAME 1
#define HAVE_SETENV_3 1
#define HAVE_STRERROR 1
#define HAVE_STRFTIME 1
#define HAVE_STRNCASECMP 1
#define HAVE_UTIME 1
#define HAVE_UTIMES 1
#define HAVE_VSNPRINTF 1
#define HAVE__EXIT 1
#define HAVE_LONG_FILE_NAMES 1

#define MAXWIN 100
#define ALLOW_SYSSCREENRC 1
#define CHECKLOGIN 1
#define PTYMODE 0620
#define DETACH 1

#define LOCK 1
#define PASSWORD 1
#define COPY_PASTE 1
#define REMOTE_DETACH 1
#define POW_DETACH 1
#define AUTO_NUKE 1
#define PSEUDOS 1
#define MULTI 1
#define MAPKEYS 1
#define COLOR 1
#define FONT 1
/* On trivm a char is already a code point (a tryte), and the console
 * and ptys carry them as they are: screen's UTF-8 decoding is for the
 * binary machines, whose text is UTF-8 bytes. */
#ifndef __trivm__
#define DW_CHARS 1
#define ENCODINGS 1
#define UTF8 1
#define SCREENENCODINGS "/pkg/share/screen/utf8encodings"   /* screen is a package (pkg/recipes) */
#endif
#define COLORS16 1
#define NETHACK 1
#define BLANKER_PRG 1

#define POSIX_HAS_A_GOOD_TCSENDBREAK 1
#define TTYVMIN 100
#define TTYVTIME 2
