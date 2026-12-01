/* sys/statvfs.h - file system statistics (syscall statfs). Sizes are in
 * trytes: one block of the trinix file system is 2187 trytes. */
#ifndef _SYS_STATVFS_H
#define _SYS_STATVFS_H
struct statvfs {
    unsigned long f_bsize, f_frsize;        /* block size */
    unsigned long f_blocks, f_bfree, f_bavail;
    unsigned long f_files, f_ffree, f_favail;
    unsigned long f_fsid, f_flag, f_namemax;
};
#define ST_RDONLY 1
#define ST_NOSUID 2
int statvfs(char *path, struct statvfs *st);
#endif
