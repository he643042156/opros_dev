/*
 * W16-B RouterOS 7.26beta7 loader/mproxy/parser table patch for the PON
 * provider: PRinf[126] registration (program 0x6c) plus HDinf CLI-path
 * entries for the four menus /interface/ethernet/pon/{mode,omci,oam,status}.
 *
 * RAM only; official files on disk are unchanged.  Single LD_PRELOAD object.
 *
 * Constants recovered from the shipped 7.26beta7 libumsg.so via REA:
 *   _ZTVN2nv7HandlerE        static VA 0x8ba34
 *   nv::handler_info::each(PRinf)  base 0x863dc, stride 0x1c, 137 entries
 *   nv::handler_info::each(HDinf)  base 0x872d8, stride 0x38, 298 entries
 *
 * HDinf slot choice (full-table dump, 2026-12-10):
 *   slot  70 'gasprofile'  path=NULL, name not in PRinf (wireless program)
 *   slot 280 'wlccfg'      path=NULL, name not in PRinf
 *   slot 279 'wlccfgrule'  path=NULL, name not in PRinf
 *   slot 282 'wlcdpathcfg' path=NULL, name not in PRinf
 * All four are dead CLI-path entries of the absent wireless/caps-man
 * programs; PRinf references are re-pointed to PRinf[126].
 *
 * Build variants (QEMU A/B, S-10):
 *   -DHDINF_N=0 : PRinf only (negative control for "is a path entry needed?")
 *   -DHDINF_N=1 : only slot 70 -> /interface/ethernet/pon/mode
 *   -DHDINF_N=4 : production, all four paths
 *   -DHDINF_OLDID=1 : id second component 0x6d00 (pre-W13-A error) for the
 *                     encoding A/B; production uses 0x6d010000.
 */
typedef unsigned int u32;
typedef unsigned long ulong;

extern void *dlopen(const char *path, int mode);
extern void *dlsym(void *handle, const char *name);
extern int mprotect(void *addr, ulong len, int prot);
extern int getpagesize(void);
extern int open(const char *path, int flags, ...);
extern int read(int fd, void *buf, u32 len);
extern int close(int fd);
extern int write(int fd, const void *buf, u32 len);
extern u32 strlen(const char *s);

#define RTLD_NOW 2
#define PROT_READ 1
#define PROT_WRITE 2

#define LIBUMSG_VTABLE_HANDLER 0x8ba34UL
#define PRINF_BASE 0x863dcUL
#define PRINF_STRIDE 0x1cUL
#define PRINF_COUNT 137UL
#define PRINF_SLOT 126UL
#define HDINF_BASE 0x872d8UL
#define HDINF_STRIDE 0x38UL
#define HDINF_COUNT 298UL
#define PON_PROGRAM_ID 0x6cUL

#ifndef HDINF_N
#define HDINF_N 4
#endif
#ifndef HDINF_OLDID
#define HDINF_OLDID 0
#endif

#if HDINF_OLDID
#define PON_HANDLER_ID (((PON_PROGRAM_ID + 1) << 8) | 0)
#else
#define PON_HANDLER_ID ((((PON_PROGRAM_ID + 1) << 8) | 1) << 16)
#endif

static const char pon_prog_name[] = "pon-provider";
static const char pon_path_mode[] = "/interface/ethernet/pon/mode";
static const char pon_path_omci[] = "/interface/ethernet/pon/omci";
static const char pon_path_oam[] = "/interface/ethernet/pon/oam";
static const char pon_path_status[] = "/interface/ethernet/pon/status";

struct hd_patch {
    u32 slot;
    const char *path;
};

#if HDINF_N == 0
static const struct hd_patch hd_patches[] = { { 0, 0 } };
#elif HDINF_N == 1
static const struct hd_patch hd_patches[] = {
    { 70, pon_path_mode },
    { 0, 0 },
};
#else
static const struct hd_patch hd_patches[] = {
    { 70, pon_path_mode },
    { 280, pon_path_omci },
    { 279, pon_path_oam },
    { 282, pon_path_status },
    { 0, 0 },
};
#endif

static int logfd = -1;

static void logmsg(const char *s)
{
    if (logfd >= 0) {
        write(logfd, s, strlen(s));
    }
}

static int is_target(void)
{
    char b[32];
    int fd = open("/proc/self/comm", 0);
    int n;

    if (fd < 0) {
        return 0;
    }
    n = read(fd, b, sizeof(b) - 1);
    close(fd);
    if (n <= 0) {
        return 0;
    }
    b[n] = 0;
    if (n && b[n - 1] == '\n') {
        b[n - 1] = 0;
    }
    if (b[0] == 'l' && b[1] == 'o' && b[2] == 'a' && b[3] == 'd' &&
        b[4] == 'e' && b[5] == 'r' && b[6] == 0) {
        return 1;
    }
    if (b[0] == 'm' && b[1] == 'p' && b[2] == 'r' && b[3] == 'o' &&
        b[4] == 'x' && b[5] == 'y' && b[6] == 0) {
        return 2;
    }
    if (b[0] == 'p' && b[1] == 'a' && b[2] == 'r' && b[3] == 's' &&
        b[4] == 'e' && b[5] == 'r' && b[6] == 0) {
        return 3;
    }
    return 0;
}

__attribute__((constructor))
static void pon_table_init(void)
{
    void *h;
    void *vt;
    char *base;
    ulong page, start, end;
    u32 *pr;
    u32 *pe;
    u32 *net = 0;
    u32 *mp = 0;
    u32 i;
    int role = is_target();

    if (!role) {
        return;
    }
    logfd = open(role == 3 ? "/ram/pon-parser-table.log"
                           : "/ram/pon-table.log",
                 0x441 /* WRONLY|CREAT|APPEND */, 0644);
    logmsg("w16b-table: start\n");

    h = dlopen("libumsg.so", RTLD_NOW);
    if (!h) {
        h = dlopen("/lib/libumsg.so", RTLD_NOW);
    }
    if (!h) {
        logmsg("w16b-table: dlopen failed\n");
        return;
    }
    vt = dlsym(h, "_ZTVN2nv7HandlerE");
    if (!vt) {
        logmsg("w16b-table: vtable not found\n");
        return;
    }
    base = (char *)vt - LIBUMSG_VTABLE_HANDLER;

    page = (ulong)getpagesize();
    start = ((ulong)(base + PRINF_BASE)) & ~(page - 1);
    end = ((ulong)(base + HDINF_BASE + HDINF_STRIDE * HDINF_COUNT) + page - 1) & ~(page - 1);
    if (mprotect((void *)start, end - start, PROT_READ | PROT_WRITE) != 0) {
        logmsg("w16b-table: mprotect failed\n");
        return;
    }

    pr = (u32 *)(base + PRINF_BASE);
    for (i = 0; i < PRINF_COUNT; i++) {
        u32 *p = pr + i * (PRINF_STRIDE / 4);
        const char *s = (const char *)p[0];
        u32 len = p[1];

        if (!s) {
            continue;
        }
        if (len == 3 && s[0] == 'n' && s[1] == 'e' && s[2] == 't') {
            net = p;
        }
        if (len == 6 && s[0] == 'm' && s[1] == 'p' && s[2] == 'r' &&
            s[3] == 'o' && s[4] == 'x' && s[5] == 'y') {
            mp = p;
        }
    }
    if (!net || !mp) {
        logmsg("w16b-table: net/mproxy not found\n");
        return;
    }

    pe = pr + PRINF_SLOT * (PRINF_STRIDE / 4);
    pe[0] = (u32)(ulong)pon_prog_name;
    pe[1] = 12;
    pe[2] = PON_PROGRAM_ID;
    pe[3] = net[3];   /* enabled licence feature pointer */
    pe[4] = mp[4];    /* scheduler flags */
    pe[5] = mp[5];

    for (i = 0; hd_patches[i].path; i++) {
        u32 *hd = (u32 *)(base + HDINF_BASE +
                          hd_patches[i].slot * HDINF_STRIDE);
        hd[0] = (u32)(ulong)pe;
        hd[1] = (u32)(ulong)pon_prog_name;
        hd[2] = 12;
        hd[3] = (u32)(ulong)hd_patches[i].path;
        hd[4] = strlen(hd_patches[i].path);
        hd[0x20 / 4] = 0;
        hd[0x24 / 4] = (u32)PON_HANDLER_ID;
    }

    logmsg("w16b-table: PRinf/HDinf patched\n");
}
