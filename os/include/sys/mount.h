/* sys/mount.h - trinix has one disk file system, on /; it can be
 * remounted read-only or read-write (syscall 60, root only). */
#ifndef _SYS_MOUNT_H
#define _SYS_MOUNT_H
int remount(char *path, int readonly);
#endif
