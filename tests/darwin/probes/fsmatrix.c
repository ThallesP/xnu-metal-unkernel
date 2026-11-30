/* fsmatrix DIR: file system calls as system software makes them, one line each (result, errno, what can be compared),
 * for comparing volumes: APFS and HFS+ on a Mac, the guest's root. DIR is an empty directory on the volume.
 * build: cc -arch arm64e -w -o fsmatrix fsmatrix.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdint.h>
#include <dirent.h>
#include <signal.h>
#include <copyfile.h>
#include <sys/stat.h>
#include <sys/attr.h>
#include <sys/clonefile.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/xattr.h>
#include <sys/acl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/snapshot.h>
#include <sys/time.h>
#include <sys/fsgetpath.h>
#define FSIOC_SYNC_VOLUME _IOW('A', 1, uint32_t)   /* sys/fsctl.h, not in the SDK */
extern int fsctl(const char *, unsigned long, void *, unsigned);
extern int openat_dprotected_np(int, const char *, int, int, int, ...);
extern int open_dprotected_np(const char *, int, int, int, ...);
extern int openbyid_np(fsid_t *, fsobj_id_t *, int);
extern int exchangedata(const char *, const char *, unsigned);
#define R(name, call) do { errno = 0; long r_ = (long)(call); int e_ = errno; printf("%-44s %s errno %d\n", name, r_ < 0 ? "-1" : r_ == 0 ? "0" : ">0", r_ < 0 ? e_ : 0); fflush(stdout); } while (0)
#define V(name, call) do { errno = 0; long r_ = (long)(call); int e_ = errno; printf("%-44s %ld errno %d\n", name, r_, r_ < 0 ? e_ : 0); fflush(stdout); } while (0)
static char dir[1024];
static const char *P(const char *n) { static char b[8][1200]; static int k; k = (k + 1) & 7; snprintf(b[k], 1200, "%s/%s", dir, n); return b[k]; }
static void mk(const char *n, const char *s) { int fd = open(P(n), O_CREAT | O_TRUNC | O_RDWR, 0644); write(fd, s, strlen(s)); close(fd); }
static char rd(const char *n) { char c = '?'; int fd = open(P(n), O_RDONLY); if (fd >= 0) { if (read(fd, &c, 1) != 1) c = '0'; close(fd); } return c; }
static void attrs(void)
{
	static const struct { const char *what; int group; } g[] = { {"cmn", 0}, {"vol", 1}, {"dir", 2}, {"file", 3}, {"cmnext", 4} };
	for (int d = 0; d < 2; d++) for (int k = 0; k < 5; k++) {
		printf("getattrlist %s %s unsupported:", d ? "dir" : "file", g[k].what);
		for (int bit = 0; bit < 32; bit++) {
			struct attrlist l; memset(&l, 0, sizeof l); l.bitmapcount = 5; uint32_t *w[] = { &l.commonattr, &l.volattr, &l.dirattr, &l.fileattr, &l.forkattr };
			if ((k == 2 && !d) || (k == 3 && d)) continue;
			*w[k] = 1u << bit; if (k == 1) l.volattr |= 0x80000000u;
			static char buf[70000]; errno = 0;
			int r = getattrlist(P(d ? "ad" : "af"), &l, buf, sizeof buf, k == 4 ? FSOPT_ATTR_CMN_EXTENDED : 0);
			if (r) printf(" %d:%d", bit, errno);
		}
		printf("\n");
	}
	for (int k = 0; k < 4; k += 3) for (int inv = 0; inv < 2; inv++) {
		printf("getattrlistbulk %s %s unsupported:", g[k].what, inv ? "pack-invalid" : "plain");
		for (int bit = 0; bit < 32; bit++) {
			struct attrlist l; memset(&l, 0, sizeof l); l.bitmapcount = 5; l.commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME; if (k) l.fileattr = 1u << bit; else l.commonattr |= 1u << bit;
			static char buf[70000]; int fd = open(P("ad"), O_RDONLY); errno = 0; int r = getattrlistbulk(fd, &l, buf, sizeof buf, inv ? FSOPT_PACK_INVAL_ATTRS : 0); int e = errno; close(fd);
			if (r < 0) printf(" %d:%d", bit, e);
		}
		printf("\n");
	}
	printf("setattrlist errnos:");
	for (int bit = 0; bit < 32; bit++) {
		struct attrlist l; memset(&l, 0, sizeof l); l.bitmapcount = 5; l.commonattr = 1u << bit; static char buf[4096]; memset(buf, 0, sizeof buf);
		size_t n = bit >= 9 && bit <= 13 ? 16 : bit == 14 ? 32 : bit >= 15 && bit <= 19 ? 4 : bit == 23 || bit == 24 ? 16 : 4;
		if (bit == 15) *(uid_t *)buf = getuid(); if (bit == 16) *(gid_t *)buf = getgid(); if (bit == 17) *(uint32_t *)buf = 0644;
		if (bit == 22) continue;
		errno = 0; int r = setattrlist(P("as"), &l, buf, n, 0); if (r) printf(" %d:%d", bit, errno);
	}
	printf("\n");
	for (uint32_t c = 0; c < 8; c++) { char n[40]; snprintf(n, 40, "setattrlist data protection class %u", c); struct attrlist l; memset(&l, 0, sizeof l); l.bitmapcount = 5; l.commonattr = 0x40000000; R(n, setattrlist(P("ad"), &l, &c, 4, 0)); }
	struct { uint32_t len; vol_capabilities_attr_t c; } cap; struct attrlist l; memset(&l, 0, sizeof l); l.bitmapcount = 5; l.volattr = ATTR_VOL_INFO | ATTR_VOL_CAPABILITIES; struct statfs sf; statfs(dir, &sf);
	if (getattrlist(sf.f_mntonname, &l, &cap, sizeof cap, 0) == 0) { printf("capabilities type %s format 0x%x interfaces 0x%x\n", sf.f_fstypename, cap.c.capabilities[0] & cap.c.valid[0], cap.c.capabilities[1] & cap.c.valid[1]); printf("interfaces: clone %d swap %d excl %d seclude %d copyfile %d exchangedata %d allocate %d punchhole %d barrier %d snapshot %d attrlist %d\n", !!(cap.c.capabilities[1] & 0x10000), !!(cap.c.capabilities[1] & 0x40000), !!(cap.c.capabilities[1] & 0x80000), !!(cap.c.capabilities[1] & 0x2), !!(cap.c.capabilities[1] & 0x20), !!(cap.c.capabilities[1] & 0x10), !!(cap.c.capabilities[1] & 0x40), !!(cap.c.capabilities[1] & 0x200000), !!(cap.c.capabilities[1] & 0x400000), !!(cap.c.capabilities[1] & 0x20000), !!(cap.c.capabilities[1] & 4)); }
}
static void renames(void)
{
	mk("r1", "1"); mk("r2", "2"); mkdir(P("rd1"), 0755); mkdir(P("rd2"), 0755); mk("rd1/x", "x"); mk("rd2/y", "y"); mk("rd2/z", "z");
	R("rename EXCL, target there", renamex_np(P("r1"), P("r2"), RENAME_EXCL));
	R("rename EXCL, new name", renamex_np(P("r1"), P("r1n"), RENAME_EXCL)); rename(P("r1n"), P("r1"));
	struct stat a, b, a2, b2; stat(P("r1"), &a); stat(P("r2"), &b);
	R("rename SWAP files", renamex_np(P("r1"), P("r2"), RENAME_SWAP));
	stat(P("r1"), &a2); stat(P("r2"), &b2); printf("  contents %c %c inodes swapped %d\n", rd("r1"), rd("r2"), a.st_ino == b2.st_ino && b.st_ino == a2.st_ino);
	int fd = open(P("rd1"), O_RDONLY); stat(P("rd1"), &a); stat(P("rd2"), &b);
	R("rename SWAP directories", renamex_np(P("rd1"), P("rd2"), RENAME_SWAP));
	stat(P("rd1"), &a2); stat(P("rd2"), &b2); printf("  x %c y %c inodes swapped %d links %d %d\n", rd("rd2/x"), rd("rd1/y"), a.st_ino == b2.st_ino && b.st_ino == a2.st_ino, a2.st_nlink, b2.st_nlink);
	char path[1100] = ""; fcntl(fd, F_GETPATH, path); printf("  open descriptor's name: %s\n", strrchr(path, '/') ? strrchr(path, '/') + 1 : "?"); close(fd);
	R("rename SWAP file and directory", renamex_np(P("r1"), P("rd1"), RENAME_SWAP));
	stat(P("r1"), &a2); stat(P("rd1"), &b2); printf("  directory %d file %d\n", S_ISDIR(a2.st_mode), S_ISREG(b2.st_mode)); renamex_np(P("r1"), P("rd1"), RENAME_SWAP);
	R("rename SWAP across directories", renamex_np(P("r1"), P("rd2/x"), RENAME_SWAP)); printf("  contents %c %c\n", rd("r1"), rd("rd2/x"));
	mkdir(P("rd1/sub"), 0755); stat(P("rd1"), &a); stat(P("rd2"), &b);
	R("rename SWAP subdirectory with a file", renamex_np(P("rd1/sub"), P("rd2/x"), RENAME_SWAP)); stat(P("rd1"), &a2); stat(P("rd2"), &b2);
	printf("  link counts %+d %+d\n", (int)a2.st_nlink - (int)a.st_nlink, (int)b2.st_nlink - (int)b.st_nlink);
	R("rename SWAP with an ancestor", renamex_np(P("rd2"), P("rd2/x"), RENAME_SWAP)); R("rename SWAP with an ancestor, reversed", renamex_np(P("rd2/x"), P("rd2"), RENAME_SWAP));
	mkdir(P("rd1/deep"), 0755); mkdir(P("rd1/deep/er"), 0755); R("rename SWAP with a far ancestor", renamex_np(P("rd1"), P("rd1/deep/er"), RENAME_SWAP)); R("rename SWAP with a far ancestor, reversed", renamex_np(P("rd1/deep/er"), P("rd1"), RENAME_SWAP));
	R("rename SWAP, target missing", renamex_np(P("r1"), P("none"), RENAME_SWAP)); R("rename SWAP, source missing", renamex_np(P("none"), P("r1"), RENAME_SWAP)); R("rename SWAP with itself", renamex_np(P("r1"), P("r1"), RENAME_SWAP));
	link(P("r2"), P("r2l")); R("rename SWAP, one is a hard link", renamex_np(P("r2l"), P("r1"), RENAME_SWAP)); printf("  contents %c %c %c\n", rd("r2l"), rd("r1"), rd("r2"));
	symlink("r1", P("rs")); R("rename SWAP, a symlink and a file", renamex_np(P("rs"), P("r1"), RENAME_SWAP)); struct stat ls; lstat(P("r1"), &ls); printf("  r1 is a symlink %d\n", S_ISLNK(ls.st_mode)); renamex_np(P("rs"), P("r1"), RENAME_SWAP);
	R("rename EXCL|SWAP", renamex_np(P("r1"), P("r2"), RENAME_EXCL | RENAME_SWAP)); R("rename NOFOLLOW_ANY", renamex_np(P("r1"), P("r1m"), 0x10)); rename(P("r1m"), P("r1"));
	R("rename RESOLVE_BENEATH", renamex_np(P("r1"), P("r1m"), 0x20)); rename(P("r1m"), P("r1")); R("rename SECLUDE", renamex_np(P("r1"), P("r1m"), 1)); rename(P("r1m"), P("r1")); R("rename unknown flag", renamex_np(P("r1"), P("r1m"), 0x100));
	mkdir(P("rl"), 0755); char ln[260]; memset(ln, 'n', 255); ln[255] = 0; char f[300]; snprintf(f, 300, "rl/%s", ln); mk(f, "L"); mk("rl/s", "S");
	R("rename SWAP with a 255-character name", renamex_np(P("rl/s"), P(f), RENAME_SWAP)); printf("  contents %c %c\n", rd("rl/s"), rd(f));
	mk("xa", "a"); mk("xb", "b"); setxattr(P("xa"), "user.a", "A", 1, 0, 0); setxattr(P("xb"), "user.b", "BB", 2, 0, 0); renamex_np(P("xa"), P("xb"), RENAME_SWAP); V("xattr followed its file through a swap", getxattr(P("xb"), "user.a", NULL, 0, 0, 0));
	chflags(P("rl/s"), UF_IMMUTABLE); R("rename SWAP, one immutable", renamex_np(P("rl/s"), P("r1"), RENAME_SWAP)); chflags(P("rl/s"), 0);
	int n = 0, bad = 0; for (int i = 0; i < 200; i++) { char a1[40], b1[40]; snprintf(a1, 40, "m%d", i); snprintf(b1, 40, "rl/q%d", i); mk(a1, i & 1 ? "p" : "q"); mk(b1, i & 1 ? "q" : "p"); } 
	for (int i = 0; i < 200; i++) { char a1[40], b1[40]; snprintf(a1, 40, "m%d", i); snprintf(b1, 40, "rl/q%d", i); if (renamex_np(P(a1), P(b1), RENAME_SWAP) == 0) n++; if (rd(a1) != (i & 1 ? 'q' : 'p') || rd(b1) != (i & 1 ? 'p' : 'q')) bad++; } printf("swap 200 pairs: %d swapped, %d wrong\n", n, bad);
	int cnt = 0; DIR *d = opendir(P("rl")); while (readdir(d)) cnt++; closedir(d); printf("  entries in the directory %d\n", cnt);
}
static void clones(void)
{
	mk("c1", "clone"); R("clonefile", clonefile(P("c1"), P("c2"), 0)); R("clonefile, target there", clonefile(P("c1"), P("c1"), 0)); R("clonefile NOFOLLOW", clonefile(P("c1"), P("c3"), CLONE_NOFOLLOW)); mkdir(P("cd"), 0755); R("clonefile of a directory", clonefile(P("cd"), P("cd2"), 0));
	int fd = open(P("c1"), O_RDONLY); R("fclonefileat", fclonefileat(fd, AT_FDCWD, P("c4"), 0)); R("fclonefileat NOOWNERCOPY", fclonefileat(fd, AT_FDCWD, P("c5"), 2)); R("fclonefileat ACL", fclonefileat(fd, AT_FDCWD, P("c6"), 4)); close(fd);
	R("copyfile CLONE", copyfile(P("c1"), P("c7"), NULL, COPYFILE_CLONE)); R("copyfile CLONE_FORCE", copyfile(P("c1"), P("c8"), NULL, COPYFILE_CLONE_FORCE)); R("copyfile ALL", copyfile(P("c1"), P("c9"), NULL, COPYFILE_ALL)); printf("  copies %c %c\n", rd("c7"), rd("c9"));
	mk("e1", "1"); mk("e2", "2"); R("exchangedata", exchangedata(P("e1"), P("e2"), 0)); printf("  contents %c %c\n", rd("e1"), rd("e2"));
}
static void fcntls(void)
{
	int fd = open(P("f"), O_CREAT | O_RDWR, 0644); ftruncate(fd, 1 << 20); write(fd, "data", 4);
	fstore_t s = { F_ALLOCATEALL, F_PEOFPOSMODE, 0, 1 << 20, 0 }; R("F_PREALLOCATE all", fcntl(fd, F_PREALLOCATE, &s)); s.fst_flags = F_ALLOCATECONTIG; R("F_PREALLOCATE contig", fcntl(fd, F_PREALLOCATE, &s)); s.fst_posmode = F_VOLPOSMODE; R("F_PREALLOCATE vol posmode", fcntl(fd, F_PREALLOCATE, &s));
	fpunchhole_t h = { 0, 0, 65536, 65536 }; R("F_PUNCHHOLE", fcntl(fd, F_PUNCHHOLE, &h)); h.fp_offset = 1; R("F_PUNCHHOLE unaligned", fcntl(fd, F_PUNCHHOLE, &h));
	ftrimactivefile_t t = { 0, 4096 }; R("F_TRIM_ACTIVE_FILE", fcntl(fd, F_TRIM_ACTIVE_FILE, &t)); fspecread_t sr = { 0, 0, 0, 4096 }; R("F_SPECULATIVE_READ", fcntl(fd, F_SPECULATIVE_READ, &sr));
	R("F_FULLFSYNC", fcntl(fd, F_FULLFSYNC)); R("F_BARRIERFSYNC", fcntl(fd, F_BARRIERFSYNC)); R("fsync", fsync(fd)); R("F_NOCACHE", fcntl(fd, F_NOCACHE, 1)); R("F_GLOBAL_NOCACHE", fcntl(fd, F_GLOBAL_NOCACHE, 1)); struct radvisory ra = { 0, 4096 }; R("F_RDADVISE", fcntl(fd, F_RDADVISE, &ra)); R("F_RDAHEAD", fcntl(fd, F_RDAHEAD, 1));
	struct log2phys lp; memset(&lp, 0, sizeof lp); R("F_LOG2PHYS", fcntl(fd, F_LOG2PHYS, &lp)); lp.l2p_contigbytes = 4096; lp.l2p_devoffset = 0; R("F_LOG2PHYS_EXT", fcntl(fd, F_LOG2PHYS_EXT, &lp));
	char b[1100]; R("F_GETPATH", fcntl(fd, F_GETPATH, b)); R("F_GETPATH_NOFIRMLINK", fcntl(fd, F_GETPATH_NOFIRMLINK, b)); V("F_GETPROTECTIONCLASS", fcntl(fd, F_GETPROTECTIONCLASS)); for (int c = 0; c < 5; c++) { char n[40]; snprintf(n, 40, "F_SETPROTECTIONCLASS %d", c); R(n, fcntl(fd, F_SETPROTECTIONCLASS, c)); }
	V("F_GETPROTECTIONLEVEL", fcntl(fd, F_GETPROTECTIONLEVEL)); R("F_CHKCLEAN", fcntl(fd, F_CHKCLEAN)); R("F_SETBACKINGSTORE", fcntl(fd, F_SETBACKINGSTORE, 1)); off_t sz = 1 << 20; R("F_SETSIZE", fcntl(fd, F_SETSIZE, &sz)); R("F_THAW_FS", fcntl(fd, F_THAW_FS)); R("F_GETNOSIGPIPE", fcntl(fd, F_GETNOSIGPIPE));
	struct flock l = { 0, 10, 0, F_WRLCK, SEEK_SET }; R("F_SETLK", fcntl(fd, F_SETLK, &l)); R("F_OFD_SETLK", fcntl(fd, F_OFD_SETLK, &l)); int f2 = open(P("f"), O_RDWR); struct flock l2 = { 0, 10, 0, F_WRLCK, SEEK_SET }; R("F_OFD_SETLK, held by another descriptor", fcntl(f2, F_OFD_SETLK, &l2)); R("flock", flock(fd, LOCK_EX | LOCK_NB)); R("flock, held", flock(f2, LOCK_EX | LOCK_NB)); struct flock q = { 0, 10, 0, F_WRLCK, SEEK_SET }; R("F_GETLK", fcntl(f2, F_GETLK, &q)); R("F_SETLEASE", fcntl(f2, 106, F_RDLCK));
	close(f2); close(fd);
	fd = open(P("sp"), O_CREAT | O_RDWR, 0644); R("ftruncate 1 TB", ftruncate(fd, 1LL << 40)); pwrite(fd, "x", 1, 1 << 20); struct stat st; fstat(fd, &st); printf("  sparse %d\n", st.st_blocks * 512 < (1 << 24)); R("SEEK_HOLE", lseek(fd, 0, SEEK_HOLE)); V("SEEK_DATA", lseek(fd, 0, SEEK_DATA)); ftruncate(fd, 0); V("SEEK_DATA, empty file", lseek(fd, 0, SEEK_DATA)); close(fd);
	struct timespec ts[2] = { { 1600000000, 123456789 }, { 1600000000, 987654321 } }; mk("ut", "t"); R("utimensat", utimensat(AT_FDCWD, P("ut"), ts, 0)); stat(P("ut"), &st); printf("  mtime nanoseconds kept %d\n", st.st_mtimespec.tv_nsec == 987654321);
	R("O_SYMLINK", close(open(P("rs"), O_SYMLINK | O_RDONLY))); R("O_NOFOLLOW_ANY on a symlink", open(P("rs"), 0x20000000 | O_RDONLY)); R("O_EVTONLY", close(open(P("f"), O_EVTONLY))); R("O_EXLOCK", close(open(P("f"), O_RDWR | O_EXLOCK | O_NONBLOCK))); R("open O_DIRECTORY of a file", open(P("f"), O_DIRECTORY)); R("O_RESOLVE_BENEATH", close(open(P("f"), 0x1000 | O_RDONLY))); R("O_UNIQUE", close(open(P("f"), 0x2000 | O_RDONLY)));
	for (int c = 0; c < 5; c++) { char n[40], f[20]; snprintf(n, 40, "open_dprotected_np class %d", c); snprintf(f, 20, "dp%d", c); int x; errno = 0; x = open_dprotected_np(P(f), O_CREAT | O_RDWR, c, 0, 0644); R(n, x); if (x >= 0) close(x); }
	fsid_t id; struct statfs sf; statfs(P("f"), &sf); stat(P("f"), &st); char gp[1100]; R("fsgetpath", fsgetpath(gp, sizeof gp, &sf.f_fsid, st.st_ino)); fsobj_id_t oi = { (uint32_t)st.st_ino, (uint32_t)(st.st_ino >> 32) }; R("openbyid_np", openbyid_np(&sf.f_fsid, &oi, O_RDONLY));
	R("sync_volume_np", sync_volume_np(dir, SYNC_VOLUME_FULLSYNC | SYNC_VOLUME_WAIT)); int fl = 0; unsigned long cmds[] = { FSIOC_SYNC_VOLUME, _IOWR('J', 1, uint64_t), _IOR('J', 19, uint64_t), _IOWR('J', 69, uint64_t), _IOW('h', 1, uint32_t), _IOR('h', 12, uint32_t) }; for (int i = 0; i < 6; i++) { char n[40]; uint64_t x[16] = { 0 }; snprintf(n, 40, "fsctl 0x%lx", cmds[i]); R(n, fsctl(P("f"), cmds[i], x, 0)); }
	int dfd = open(dir, O_RDONLY); struct attrlist al; memset(&al, 0, sizeof al); al.bitmapcount = 5; al.commonattr = ATTR_BULK_REQUIRED; char buf[4096]; R("fs_snapshot_list", fs_snapshot_list(dfd, &al, buf, sizeof buf, 0)); close(dfd);
}
static void others(void)
{
	static char big[2 << 20]; memset(big, 'x', sizeof big); mk("x", "x"); static const int sz[] = { 1, 3802, 4096, 65536, 131072, 1 << 20 };
	for (int i = 0; i < 6; i++) { char n[40]; snprintf(n, 40, "setxattr %d bytes", sz[i]); R(n, setxattr(P("x"), "user.big", big, sz[i], 0, 0)); V("  read back", getxattr(P("x"), "user.big", big, sizeof big, 0, 0)); }
	R("setxattr CREATE, there", setxattr(P("x"), "user.big", "a", 1, 0, XATTR_CREATE)); R("setxattr REPLACE, missing", setxattr(P("x"), "user.none", "a", 1, 0, XATTR_REPLACE)); R("setxattr position", setxattr(P("x"), "user.big", "a", 1, 10, 0)); R("setxattr resource fork at 4096", setxattr(P("x"), XATTR_RESOURCEFORK_NAME, big, 4096, 4096, 0)); V("  its size", getxattr(P("x"), XATTR_RESOURCEFORK_NAME, NULL, 0, 0, 0)); R("setxattr FinderInfo 32", setxattr(P("x"), XATTR_FINDERINFO_NAME, big, 32, 0, 0)); R("setxattr FinderInfo 16", setxattr(P("x"), XATTR_FINDERINFO_NAME, big, 16, 0, 0)); char nm[200]; memset(nm, 'n', 199); nm[127] = 0; R("setxattr name of 127", setxattr(P("x"), nm, "a", 1, 0, 0)); nm[127] = 'n'; nm[128] = 0; R("setxattr name of 128", setxattr(P("x"), nm, "a", 1, 0, 0)); R("setxattr on a directory", setxattr(P("ad"), "user.d", "a", 1, 0, 0)); R("setxattr on a symlink", setxattr(P("rs"), "user.s", "a", 1, 0, XATTR_NOFOLLOW)); R("removexattr missing", removexattr(P("x"), "user.no", 0)); R("setxattr compression xattr", setxattr(P("x"), "com.apple.decmpfs", "abc", 3, 0, XATTR_SHOWCOMPRESSION)); R("listxattr", listxattr(P("x"), big, sizeof big, 0));
	acl_t a = acl_from_text("!#acl 1\nuser:FFFFEEEE-DDDD-CCCC-BBBB-AAAA00000000:root:0:allow:read\n"); R("acl_set_file", a ? acl_set_file(P("x"), ACL_TYPE_EXTENDED, a) : -1); R("acl_get_file", acl_get_file(P("x"), ACL_TYPE_EXTENDED) ? 0 : -1); R("acl on a directory", a ? acl_set_file(P("ad"), ACL_TYPE_EXTENDED, a) : -1);
	static const unsigned fl[] = { UF_NODUMP, UF_HIDDEN, UF_TRACKED, UF_COMPRESSED, UF_OPAQUE, UF_DATAVAULT, UF_APPEND, UF_IMMUTABLE }; for (int i = 0; i < 8; i++) { mk("fl", "f"); char n[40]; snprintf(n, 40, "chflags 0x%x", fl[i]); R(n, chflags(P("fl"), fl[i])); struct stat s; stat(P("fl"), &s); printf("  flags 0x%x\n", s.st_flags & ~0x40u); chflags(P("fl"), 0); unlink(P("fl")); }
	R("link", link(P("x"), P("xl"))); R("link of a directory", link(P("ad"), P("adl"))); R("link to a symlink", linkat(AT_FDCWD, P("rs"), AT_FDCWD, P("rsl"), 0)); R("mkfifo", mkfifo(P("ff"), 0644)); int s = socket(AF_UNIX, SOCK_STREAM, 0); chdir(dir); struct sockaddr_un u; memset(&u, 0, sizeof u); u.sun_family = AF_UNIX; strcpy(u.sun_path, "sock"); R("bind a socket", bind(s, (struct sockaddr *)&u, sizeof u)); close(s);
	char ln[300]; memset(ln, 'l', 299); ln[255] = 0; mkdir(P("ln"), 0755); char f[320]; snprintf(f, 320, "ln/%s", ln); R("name of 255", close(open(P(f), O_CREAT | O_RDWR, 0644))); ln[255] = 'l'; ln[256] = 0; snprintf(f, 320, "ln/%s", ln); R("name of 256", open(P(f), O_CREAT | O_RDWR, 0644)); R("name of invalid UTF-8", open(P("ln/\xff\xfe"), O_CREAT | O_RDWR, 0644)); mk("ln/\xc3\xa9", "e"); R("composed name, decomposed lookup", access(P("ln/e\xcc\x81"), F_OK)); mk("ln/Case", "c"); R("case variant lookup", access(P("ln/cASE"), F_OK));
	static const struct { const char *n; int v; } pc[] = { {"LINK_MAX", _PC_LINK_MAX}, {"NAME_MAX", _PC_NAME_MAX}, {"CASE_SENSITIVE", _PC_CASE_SENSITIVE}, {"CASE_PRESERVING", _PC_CASE_PRESERVING}, {"XATTR_SIZE_BITS", _PC_XATTR_SIZE_BITS}, {"MIN_HOLE_SIZE", _PC_MIN_HOLE_SIZE}, {"NO_TRUNC", _PC_NO_TRUNC}, {"CHOWN_RESTRICTED", _PC_CHOWN_RESTRICTED}, {"FILESIZEBITS", _PC_FILESIZEBITS}, {"2_SYMLINKS", _PC_2_SYMLINKS}, {"AUTH_OPAQUE", _PC_AUTH_OPAQUE_NP}, {"EXTENDED_SECURITY", _PC_EXTENDED_SECURITY_NP} }; for (int i = 0; i < 12; i++) V(pc[i].n, pathconf(P("x"), pc[i].v));
	int fd = open(P("mm"), O_CREAT | O_RDWR, 0644); ftruncate(fd, 65536); char *m = mmap(0, 65536, 3, MAP_SHARED, fd, 0); R("mmap shared", m == MAP_FAILED ? -1 : 0); if (m != MAP_FAILED) { m[40000] = 'M'; R("msync", msync(m, 65536, MS_SYNC)); char c = 0; pread(fd, &c, 1, 40000); printf("  seen %c\n", c); munmap(m, 65536); } close(fd);
	R("unlink of a directory", unlink(P("ad"))); R("rmdir of a full directory", rmdir(P("ln"))); R("unlinkat NODELETEBUSY", unlinkat(AT_FDCWD, P("mm"), 0x1000)); R("freadlink", freadlink(open(P("rs"), O_SYMLINK), f, 300)); struct statfs sf; R("getattrlistat", ({ struct attrlist l; memset(&l, 0, sizeof l); l.bitmapcount = 5; l.commonattr = ATTR_CMN_OBJID; char b[64]; getattrlistat(AT_FDCWD, P("x"), &l, b, 64, 0); })); R("searchfs", ({ struct fssearchblock sb; memset(&sb, 0, sizeof sb); unsigned long n = 0; struct searchstate ss; searchfs(dir, &sb, &n, 0, 0, &ss); }));
}
int main(int argc, char **argv)
{
	if (argc < 2) return 2; snprintf(dir, sizeof dir, "%s", argv[1]); setbuf(stdout, NULL); signal(SIGSYS, SIG_IGN); signal(SIGXFSZ, SIG_IGN); umask(022);
	mkdir(P("ad"), 0755); mk("af", "f"); mk("as", "s"); mk("ad/one", "1");
	renames(); attrs(); clones(); fcntls(); others(); printf("fsmatrix: done\n"); return 0;
}
