/*
 * Monitor de Recursos — monitor de sistema ultraleve para Linux.
 *
 * C + GTK3 + cairo. Uma única área de desenho, nenhum widget extra.
 * Dados lidos direto do kernel (/proc e /sys) com descritores mantidos
 * abertos e pread(), sem fork/exec periódico. Atualiza 1x por segundo.
 */
#include <gtk/gtk.h>
#include <glib-unix.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define HIST      60          /* segundos de histórico nos gráficos */
#define MAXCPU    256
#define MAXGPU    4
#define MAXENG    8           /* motores por GPU (render, cópia, vídeo…) */
#define MAXCLI    128         /* processos com a GPU aberta */
#define DRM_EVERY 10          /* redescobre clientes da GPU a cada N s */
#define NPROBE    30          /* sondas de latência guardadas (≈60 s) */
#define PROBE_IP  "1.1.1.1"   /* alvo da medição de latência (TCP 443) */
#define PROBE_PORT 443
#define PROC_EVERY 2          /* varredura de processos a cada N segundos */
#define MAXGRP    1024        /* nomes de processos distintos */
#define ST_DOWN_URL "https://speed.cloudflare.com/__down?bytes=25000000"
#define ST_UP_URL   "https://speed.cloudflare.com/__up"

/* layout */
#define P      14.0
#define GAP    12.0
#define COLMIN 440.0
#define H_HEAD 36.0
#define H_CPU  196.0
#define H_RAM  176.0
#define H_NET  300.0
#define ROW_H  26.0

/* ------------------------------------------------------------------ */
typedef struct { double r, g, b; } Col;
static const Col BG = {.07, .08, .10}, CARD = {.12, .13, .16}, TRACK = {.21, .23, .27},
                 TXT = {.94, .95, .97}, DIM = {.58, .62, .68}, GREEN = {.24, .86, .52},
                 YELLOW = {1, .76, .10}, RED = {1, .34, .34}, CYAN = {.22, .74, 1},
                 PURPLE = {.74, .48, 1}, ORANGE = {1, .55, .25};

typedef struct { float v[HIST]; int head, n; } Hist;
static void hist_push(Hist *h, float x) {
    h->v[h->head] = x; h->head = (h->head + 1) % HIST; if (h->n < HIST) h->n++;
}
static float hist_get(const Hist *h, int i) { return h->v[(h->head - h->n + i + HIST * 2) % HIST]; }
static float hist_max(const Hist *h) {
    float m = 0; for (int i = 0; i < h->n; i++) if (hist_get(h, i) > m) m = hist_get(h, i);
    return m;
}

enum { GK_OTHER, GK_AMDGPU, GK_INTEL, GK_NVIDIA };
typedef struct {
    char name[64], drv[16];
    const char *tag;
    char pdev[16];            /* endereço PCI, casa com drm-pdev do fdinfo */
    int kind, fd_status, fd_busy, fd_freq, fd_temp, fd_vused, fd_vtotal, maxfreq;
    char eng[MAXENG][24]; int neng;
    double acc[MAXENG], acct[MAXENG];
    int active, has_busy, freq;
    float busy, gbusy, temp; double vused, vtotal; /* GiB */
    Hist h;
} Gpu;

/* um cliente DRM = um arquivo de /dev/dri aberto por algum processo */
typedef struct {
    int pid, fdn, fd, gpu; long cid; unsigned gen;
    unsigned long long v[MAXENG], t[MAXENG]; char has[MAXENG];
} DrmCli;

typedef struct { int pid; unsigned long long ticks, start; } PSamp;
typedef struct { char name[24]; double cpu, mb; int count; } Grp;

static struct {
    GtkWidget *area;
    gint64 last_t;
    unsigned tick;
    /* CPU */
    int fd_stat, ncpu, fd_temp;
    unsigned long long ptot[MAXCPU + 1], pidle[MAXCPU + 1];
    float cpu, core[MAXCPU], temp;
    Hist cpu_h;
    /* RAM */
    int fd_mem;
    double mem_total, mem_used, mem_avail, swap_total, swap_used; /* GiB */
    float mem_pct;
    Hist mem_h;
    /* GPU */
    Gpu gpu[MAXGPU]; int ngpu;
    DrmCli cli[MAXCLI]; int ncli; unsigned cgen; gint64 drm_t;
    /* Rede */
    char iface[32];
    int wireless, fd_rx, fd_tx, fd_wifi, wifi_q, wifi_dbm;
    unsigned long long prx, ptx;
    double rx, tx; /* bits/s */
    Hist rx_h, tx_h;
    /* Latência */
    int probe_fd; guint probe_src; gint64 probe_t0;
    signed char pok[NPROBE]; float pms[NPROBE]; int pn, phead;
    /* Teste de velocidade */
    int st_state; /* 0 ocioso, 1 download, 2 upload, 3 pronto */
    double st_down, st_up;
    double bx, by, bw, bh; /* retângulo do botão */
    /* Processos */
    DIR *procdir;
    PSamp *pprev, *pcur; int npprev, pcap, nproc;
    Grp grp[MAXGRP]; int ngrp, psort; /* 0 = CPU, 1 = RAM */
    Grp *top[MAXGRP];
    gint64 pscan_t;
    double t_cpu[4], t_ram[4];    /* retângulos das abas */
    /* O próprio app */
    int fd_self, fd_selfm;
    unsigned long long pself;
    float self_cpu, self_mb;
    double uptime_s;
    long clk, page;
} S;

/* ------------------------------------------------------------------ */
static ssize_t rd(int fd, char *buf, size_t n) {
    if (fd < 0) { buf[0] = 0; return -1; }
    ssize_t r = pread(fd, buf, n - 1, 0);
    buf[r > 0 ? r : 0] = 0;
    return r;
}
static unsigned long long rd_u64(int fd) {
    char b[32]; return rd(fd, b, sizeof b) > 0 ? strtoull(b, NULL, 10) : 0;
}
static int open_ro(const char *p) { return open(p, O_RDONLY | O_CLOEXEC); }
static int open_fmt(const char *fmt, const char *a, const char *b) {
    char p[256]; snprintf(p, sizeof p, fmt, a, b); return open_ro(p);
}

/* ---------------------------- CPU --------------------------------- */
static void read_cpu(void) {
    static char buf[32768];
    if (rd(S.fd_stat, buf, sizeof buf) <= 0) return;
    char *p = buf;
    while (p && !strncmp(p, "cpu", 3)) {
        char *q = p + 3;
        int k = (*q == ' ') ? 0 : 1 + (int)strtol(q, &q, 10);
        if (k > MAXCPU) break;
        unsigned long long v[8], tot = 0;
        for (int i = 0; i < 8; i++) { v[i] = strtoull(q, &q, 10); tot += v[i]; }
        unsigned long long idle = v[3] + v[4];
        unsigned long long dt = tot - S.ptot[k], di = idle - S.pidle[k];
        float pct = (S.ptot[k] && dt) ? 100.f * (float)(dt - di) / (float)dt : 0.f;
        S.ptot[k] = tot; S.pidle[k] = idle;
        if (k == 0) S.cpu = pct; else { S.core[k - 1] = pct; if (k > S.ncpu) S.ncpu = k; }
        p = strchr(p, '\n'); if (p) p++;
    }
    hist_push(&S.cpu_h, S.cpu);
    if (S.fd_temp >= 0) S.temp = rd_u64(S.fd_temp) / 1000.f;
}

static void find_temp_sensor(void) {
    static const char *pref[] = {"k10temp", "coretemp", "zenpower", "cpu_thermal", "acpitz"};
    S.fd_temp = -1;
    for (unsigned p = 0; p < G_N_ELEMENTS(pref) && S.fd_temp < 0; p++)
        for (int i = 0; i < 16; i++) {
            char path[96], name[32];
            snprintf(path, sizeof path, "/sys/class/hwmon/hwmon%d/name", i);
            int fd = open_ro(path); if (fd < 0) continue;
            rd(fd, name, sizeof name); close(fd);
            name[strcspn(name, "\n")] = 0;
            if (strcmp(name, pref[p])) continue;
            snprintf(path, sizeof path, "/sys/class/hwmon/hwmon%d/temp1_input", i);
            if ((S.fd_temp = open_ro(path)) >= 0) break;
        }
}

/* ---------------------------- RAM --------------------------------- */
static double mi(const char *buf, const char *key) {
    const char *p = strstr(buf, key);
    return p ? strtod(p + strlen(key), NULL) / 1048576.0 : 0; /* kB -> GiB */
}
static void read_mem(void) {
    static char buf[8192];
    if (rd(S.fd_mem, buf, sizeof buf) <= 0) return;
    S.mem_total = mi(buf, "MemTotal:");
    S.mem_avail = mi(buf, "\nMemAvailable:");
    S.mem_used = S.mem_total - S.mem_avail;
    S.swap_total = mi(buf, "\nSwapTotal:");
    S.swap_used = S.swap_total - mi(buf, "\nSwapFree:");
    S.mem_pct = S.mem_total > 0 ? (float)(100 * S.mem_used / S.mem_total) : 0;
    hist_push(&S.mem_h, S.mem_pct);
}

/* ---------------------------- GPU --------------------------------- */
/* Nome amigável a partir do pci.ids (lido uma única vez, na abertura). */
static void pci_name(unsigned ven, unsigned dev, char *out, size_t n) {
    static const char *db[] = {"/usr/share/misc/pci.ids", "/usr/share/hwdata/pci.ids"};
    const char *vname = ven == 0x8086 ? "Intel" : ven == 0x1002 ? "AMD" : ven == 0x10de ? "NVIDIA" : "GPU";
    snprintf(out, n, "%s (%04x)", vname, dev);
    FILE *f = NULL;
    for (unsigned i = 0; i < G_N_ELEMENTS(db) && !f; i++) f = fopen(db[i], "re");
    if (!f) return;
    char line[512], vkey[8], dkey[8]; int inv = 0;
    snprintf(vkey, sizeof vkey, "%04x ", ven); snprintf(dkey, sizeof dkey, "\t%04x ", dev);
    while (fgets(line, sizeof line, f)) {
        if (!inv) { inv = !strncmp(line, vkey, 5); continue; }
        if (line[0] != '\t' && line[0] != '#') break;
        if (strncmp(line, dkey, 6)) continue;
        char *s = line + 6; while (*s == ' ') s++;
        s[strcspn(s, "\n")] = 0;
        char *a = strchr(s, '['), *b = a ? strchr(a, ']') : NULL; /* "Jet PRO [Radeon R5 M230 / …]" */
        if (a && b) { *b = 0; s = a + 1; }
        char *sl = strstr(s, " / "); if (sl) *sl = 0;
        if (!g_str_has_prefix(s, vname)) snprintf(out, n, "%s %.50s", vname, s);
        else snprintf(out, n, "%.60s", s);
        break;
    }
    fclose(f);
}

static void find_gpus(void) {
    for (int c = 0; c < 16 && S.ngpu < MAXGPU; c++) {
        char base[64], p[160], lnk[512], buf[64];
        snprintf(base, sizeof base, "/sys/class/drm/card%d/device", c);
        snprintf(p, sizeof p, "%s/driver", base);
        ssize_t l = readlink(p, lnk, sizeof lnk - 1); if (l <= 0) continue;
        lnk[l] = 0;
        Gpu *g = &S.gpu[S.ngpu++];
        memset(g, 0, sizeof *g);
        g->fd_status = g->fd_busy = g->fd_freq = g->fd_temp = g->fd_vused = g->fd_vtotal = -1;
        g_strlcpy(g->drv, strrchr(lnk, '/') + 1, sizeof g->drv);
        if ((l = readlink(base, lnk, sizeof lnk - 1)) > 0) { lnk[l] = 0; g_strlcpy(g->pdev, strrchr(lnk, '/') + 1, sizeof g->pdev); }
        unsigned ven = 0, dev = 0; int fd;
        if ((fd = open_fmt("%s/%s", base, "vendor")) >= 0) { rd(fd, buf, sizeof buf); ven = strtoul(buf, 0, 16); close(fd); }
        if ((fd = open_fmt("%s/%s", base, "device")) >= 0) { rd(fd, buf, sizeof buf); dev = strtoul(buf, 0, 16); close(fd); }
        pci_name(ven, dev, g->name, sizeof g->name);
        g->fd_status = open_fmt("%s/%s", base, "power/runtime_status");
        g->tag = "dedicada";
        if ((fd = open_fmt("%s/%s", base, "boot_vga")) >= 0) {
            rd(fd, buf, sizeof buf); if (buf[0] == '1') g->tag = "integrada"; close(fd);
        }
        char card[16]; snprintf(card, sizeof card, "card%d", c);
        if (!strcmp(g->drv, "amdgpu")) {
            g->kind = GK_AMDGPU; g->has_busy = 1;
            g->fd_busy = open_fmt("%s/%s", base, "gpu_busy_percent");
            g->fd_vused = open_fmt("%s/%s", base, "mem_info_vram_used");
            g->fd_vtotal = open_fmt("%s/%s", base, "mem_info_vram_total");
        } else if (!strcmp(g->drv, "i915") || !strcmp(g->drv, "xe")) {
            /* uso vem do fdinfo dos processos (ver drm_discover/drm_sample) */
            g->kind = GK_INTEL; g->has_busy = 1;
            g->fd_freq = open_fmt("/sys/class/drm/%s/%s", card, "gt_act_freq_mhz");
            if (g->fd_freq < 0) g->fd_freq = open_fmt("%s/%s", base, "tile0/gt0/freq0/act_freq");
            if ((fd = open_fmt("/sys/class/drm/%s/%s", card, "gt_RP0_freq_mhz")) >= 0 ||
                (fd = open_fmt("%s/%s", base, "tile0/gt0/freq0/rp0_freq")) >= 0) {
                g->maxfreq = (int)rd_u64(fd); close(fd);
            }
        } else if (!strcmp(g->drv, "nvidia")) {
            g->kind = GK_NVIDIA;
        }
        if (g->kind != GK_INTEL && g->kind != GK_NVIDIA) { /* temperatura via hwmon */
            snprintf(p, sizeof p, "%s/hwmon", base);
            DIR *d = opendir(p);
            if (d) {
                struct dirent *e;
                while ((e = readdir(d)) && g->fd_temp < 0)
                    if (!strncmp(e->d_name, "hwmon", 5)) {
                        snprintf(lnk, sizeof lnk, "%s/hwmon/%s/temp1_input", base, e->d_name);
                        g->fd_temp = open_ro(lnk);
                        if (g->kind == GK_OTHER) {
                            snprintf(lnk, sizeof lnk, "%s/hwmon/%s/freq1_input", base, e->d_name);
                            g->fd_freq = open_ro(lnk);
                        }
                    }
                closedir(d);
            }
        }
    }
    if (S.ngpu < 2) for (int i = 0; i < S.ngpu; i++) S.gpu[i].tag = NULL;
}

/* ---- Uso de GPU via fdinfo do DRM (i915/xe), sem root ----
 * Cada processo que usa a GPU expõe em /proc/<pid>/fdinfo/<fd> o tempo
 * acumulado em cada motor ("drm-engine-render: N ns"; no xe, ciclos).
 * Descobrimos esses arquivos a cada DRM_EVERY s e, a cada segundo,
 * relemos só eles (descritores mantidos abertos). */
static int eng_idx(Gpu *g, const char *name, size_t len) {
    if (len >= sizeof g->eng[0]) len = sizeof g->eng[0] - 1;
    for (int i = 0; i < g->neng; i++)
        if (!strncmp(g->eng[i], name, len) && !g->eng[i][len]) return i;
    if (g->neng >= MAXENG) return -1;
    memcpy(g->eng[g->neng], name, len); g->eng[g->neng][len] = 0;
    return g->neng++;
}
/* lê o fdinfo; com acumular=1 soma os deltas nos motores da GPU */
static int drm_parse(DrmCli *c, const char *buf, int acumular) {
    Gpu *g = &S.gpu[c->gpu];
    for (const char *p = buf; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : NULL) {
        int cyc = 0, tot = 0; const char *name;
        if (!strncmp(p, "drm-engine-", 11)) {
            name = p + 11;
            if (!strncmp(name, "capacity-", 9)) continue;
        } else if (!strncmp(p, "drm-cycles-", 11)) { name = p + 11; cyc = 1; }
        else if (!strncmp(p, "drm-total-cycles-", 17)) { name = p + 17; tot = 1; }
        else continue;
        const char *colon = strchr(name, ':'); if (!colon) continue;
        int k = eng_idx(g, name, (size_t)(colon - name)); if (k < 0) continue;
        unsigned long long v = strtoull(colon + 1, NULL, 10);
        if (tot) {
            if (acumular && (c->has[k] & 2) && v >= c->t[k]) g->acct[k] = fmax(g->acct[k], (double)(v - c->t[k]));
            c->t[k] = v; c->has[k] |= 2;
        } else {
            if (acumular && (c->has[k] & 1) && v >= c->v[k]) g->acc[k] += (double)(v - c->v[k]);
            c->v[k] = v; c->has[k] |= 1; (void)cyc;
        }
    }
    return 0;
}
static long fdinfo_field(const char *buf, const char *key, char *out, size_t n) {
    const char *p = strstr(buf, key); if (!p) return -1;
    p += strlen(key); while (*p == ' ' || *p == '\t') p++;
    if (out) { size_t i = 0; while (p[i] && p[i] != '\n' && i < n - 1) { out[i] = p[i]; i++; } out[i] = 0; }
    return strtol(p, NULL, 10);
}
static void drm_discover(void) {
    int any = 0;
    for (int i = 0; i < S.ngpu; i++) any |= S.gpu[i].kind == GK_INTEL;
    if (!any) return;
    S.cgen++;
    char path[64], lnk[64], buf[2048];
    for (int i = 0; i < S.npprev; i++) {
        int pid = S.pprev[i].pid;
        snprintf(path, sizeof path, "/proc/%d/fd", pid);
        DIR *d = opendir(path);          /* processos de outros usuários: falha rápido */
        if (!d) continue;
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            ssize_t l = readlinkat(dirfd(d), e->d_name, lnk, sizeof lnk - 1);
            if (l < 9 || strncmp(lnk, "/dev/dri/", 9)) continue;
            int fdn = atoi(e->d_name), found = 0;
            for (int k = 0; k < S.ncli; k++)
                if (S.cli[k].pid == pid && S.cli[k].fdn == fdn) { S.cli[k].gen = S.cgen; found = 1; break; }
            if (found || S.ncli >= MAXCLI) continue;
            snprintf(path, sizeof path, "/proc/%d/fdinfo/%d", pid, fdn);
            int fd = open_ro(path);
            if (fd < 0) continue;
            char pdev[24];
            rd(fd, buf, sizeof buf);
            long cid = fdinfo_field(buf, "drm-client-id:", NULL, 0);
            int gi = -1;
            if (cid >= 0 && fdinfo_field(buf, "drm-pdev:", pdev, sizeof pdev) >= 0)
                for (int k = 0; k < S.ngpu; k++)
                    if (S.gpu[k].kind == GK_INTEL && !strcmp(S.gpu[k].pdev, pdev)) gi = k;
            for (int k = 0; k < S.ncli && gi >= 0; k++) /* mesmo cliente em outro fd */
                if (S.cli[k].gpu == gi && S.cli[k].cid == cid) { S.cli[k].gen = S.cgen; gi = -1; }
            if (gi < 0) { close(fd); continue; }
            DrmCli *c = &S.cli[S.ncli++];
            memset(c, 0, sizeof *c);
            c->pid = pid; c->fdn = fdn; c->fd = fd; c->gpu = gi; c->cid = cid; c->gen = S.cgen;
            drm_parse(c, buf, 0);
        }
        closedir(d);
    }
    for (int k = 0; k < S.ncli;) /* remove os que sumiram */
        if (S.cli[k].gen != S.cgen) { close(S.cli[k].fd); S.cli[k] = S.cli[--S.ncli]; }
        else k++;
}
static void drm_sample(void) {
    gint64 now = g_get_monotonic_time();
    double dtns = S.drm_t ? (now - S.drm_t) * 1000.0 : 0;
    S.drm_t = now;
    for (int i = 0; i < S.ngpu; i++) { memset(S.gpu[i].acc, 0, sizeof S.gpu[i].acc); memset(S.gpu[i].acct, 0, sizeof S.gpu[i].acct); }
    char buf[2048];
    for (int k = 0; k < S.ncli;) {
        DrmCli *c = &S.cli[k];
        if (rd(c->fd, buf, sizeof buf) <= 0 || fdinfo_field(buf, "drm-client-id:", NULL, 0) != c->cid) {
            close(c->fd); S.cli[k] = S.cli[--S.ncli]; continue; /* fechado ou reaproveitado */
        }
        drm_parse(c, buf, dtns > 0);
        k++;
    }
    for (int i = 0; i < S.ngpu; i++) {
        Gpu *g = &S.gpu[i];
        if (g->kind != GK_INTEL || dtns <= 0) continue;
        double best = 0; /* uso da GPU = motor mais ocupado */
        for (int e = 0; e < g->neng; e++) {
            double b = g->acct[e] > 0 ? 100.0 * g->acc[e] / g->acct[e] : 100.0 * g->acc[e] / dtns;
            if (b > best) best = b;
        }
        g->gbusy = (float)fmin(best, 100);
    }
}

static void read_gpus(void) {
    for (int i = 0; i < S.ngpu; i++) {
        Gpu *g = &S.gpu[i];
        char b[32];
        /* GPU em suspensão: não tocar em nada que a acorde */
        rd(g->fd_status, b, sizeof b);
        g->active = g->fd_status < 0 || strncmp(b, "suspended", 9) != 0;
        g->busy = 0;
        if (!g->active) { hist_push(&g->h, 0); continue; }
        if (g->kind == GK_AMDGPU) {
            g->busy = (float)rd_u64(g->fd_busy);
            g->vused = rd_u64(g->fd_vused) / 1073741824.0;
            g->vtotal = rd_u64(g->fd_vtotal) / 1073741824.0;
        } else if (g->kind == GK_INTEL) {
            g->busy = g->gbusy;
        }
        g->freq = (g->fd_freq >= 0 && (g->kind != GK_INTEL || g->busy >= 1)) ? (int)rd_u64(g->fd_freq) : 0;
        if (g->kind == GK_OTHER && g->freq > 100000) g->freq /= 1000000; /* hwmon em Hz */
        if (g->fd_temp >= 0) g->temp = rd_u64(g->fd_temp) / 1000.f;
        hist_push(&g->h, g->busy);
    }
}

/* -------------------------- Processos ----------------------------- */
static int grp_cmp(const void *a, const void *b) {
    const Grp *x = *(Grp *const *)a, *y = *(Grp *const *)b;
    double vx = S.psort ? x->mb : x->cpu, vy = S.psort ? y->mb : y->cpu;
    if (vx != vy) return vx < vy ? 1 : -1;
    return y->mb > x->mb ? 1 : y->mb < x->mb ? -1 : 0;
}
static void sort_groups(void) {
    for (int i = 0; i < S.ngrp; i++) S.top[i] = &S.grp[i];
    qsort(S.top, S.ngrp, sizeof S.top[0], grp_cmp);
}

/* Lê /proc/<pid>/stat de todos os processos (uma leitura cada) e
 * agrupa por nome, como "chrome ×24". /proc é listado em ordem de PID,
 * então casar com a amostra anterior é um merge linear, sem hash. */
static void scan_procs(void) {
    if (!S.procdir) S.procdir = opendir("/proc"); else rewinddir(S.procdir);
    if (!S.procdir) return;
    gint64 now = g_get_monotonic_time();
    double dt = S.pscan_t ? (now - S.pscan_t) / 1e6 : 0;
    S.pscan_t = now;
    static int hidx[2048]; static unsigned hgen[2048], gen;
    gen++;
    S.ngrp = 0;
    int dfd = dirfd(S.procdir), n = 0, j = 0;
    struct dirent *e;
    while ((e = readdir(S.procdir))) {
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        char path[300], buf[1024];
        snprintf(path, sizeof path, "%s/stat", e->d_name);
        int fd = openat(dfd, path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        ssize_t r = read(fd, buf, sizeof buf - 1); close(fd);
        if (r <= 0) continue;
        buf[r] = 0;
        char *lp = strchr(buf, '('), *rp = strrchr(buf, ')');
        if (!lp || !rp || rp < lp) continue;
        unsigned long long ut = 0, st = 0, start = 0; long rss = 0;
        if (sscanf(rp + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu %*d %*d %*d %*d %*d %*d %llu %*u %ld",
                   &ut, &st, &start, &rss) != 4) continue;
        int pid = atoi(e->d_name);
        if (n >= S.pcap) {
            S.pcap = S.pcap ? S.pcap * 2 : 1024;
            S.pcur = g_renew(PSamp, S.pcur, S.pcap);
        }
        unsigned long long ticks = ut + st, d = 0;
        while (j < S.npprev && S.pprev[j].pid < pid) j++;
        if (j < S.npprev && S.pprev[j].pid == pid && S.pprev[j].start == start && ticks >= S.pprev[j].ticks)
            d = ticks - S.pprev[j].ticks;
        S.pcur[n++] = (PSamp){pid, ticks, start};

        /* nome: threads do kernel (sem memória) viram um grupo só */
        char name[24];
        if (rss == 0) strcpy(name, "kernel (sistema)");
        else {
            size_t len = (size_t)(rp - lp - 1); if (len > 15) len = 15;
            for (size_t k = 0; k < len; k++) {
                unsigned char ch = (unsigned char)lp[1 + k];
                name[k] = (ch >= 32 && ch < 127) ? (char)ch : '?';
            }
            name[len] = 0;
        }
        unsigned h = 2166136261u;
        for (char *c = name; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
        h &= 2047;
        Grp *g = NULL;
        while (hgen[h] == gen) {
            if (!strcmp(S.grp[hidx[h]].name, name)) { g = &S.grp[hidx[h]]; break; }
            h = (h + 1) & 2047;
        }
        if (!g) {
            if (S.ngrp >= MAXGRP) continue;
            hgen[h] = gen; hidx[h] = S.ngrp;
            g = &S.grp[S.ngrp++];
            memset(g, 0, sizeof *g); strcpy(g->name, name);
        }
        g->count++;
        g->cpu += (double)d;
        g->mb += rss * (double)S.page / 1048576.0;
    }
    for (int i = 0; i < S.ngrp; i++) /* ticks -> % da máquina toda */
        S.grp[i].cpu = dt > 0 ? S.grp[i].cpu / S.clk / dt * 100.0 / fmax(S.ncpu, 1) : 0;
    PSamp *t = S.pprev; S.pprev = S.pcur; S.pcur = t;
    int oc = S.pcap; S.npprev = n; S.nproc = n;
    S.pcur = g_renew(PSamp, S.pcur, oc); /* mantém as duas com a mesma capacidade */
    sort_groups();
}

/* ---------------------------- Rede -------------------------------- */
static void detect_iface(void) {
    char best[32] = "", ifn[32];
    unsigned long dst, gw; unsigned flags; int metric, bestm = 1 << 30;
    FILE *f = fopen("/proc/net/route", "re");
    if (f) {
        char line[256];
        while (fgets(line, sizeof line, f))
            if (sscanf(line, "%31s %lx %lx %x %*d %*d %d", ifn, &dst, &gw, &flags, &metric) == 5 &&
                dst == 0 && (flags & 1) && metric < bestm) { bestm = metric; strcpy(best, ifn); }
        fclose(f);
    }
    if (!strcmp(best, S.iface)) return;
    if (S.fd_rx >= 0) close(S.fd_rx);
    if (S.fd_tx >= 0) close(S.fd_tx);
    S.fd_rx = S.fd_tx = -1; S.prx = S.ptx = 0; S.wireless = 0;
    strcpy(S.iface, best);
    if (!best[0]) return;
    char p[128];
    snprintf(p, sizeof p, "/sys/class/net/%s/statistics/rx_bytes", best); S.fd_rx = open_ro(p);
    snprintf(p, sizeof p, "/sys/class/net/%s/statistics/tx_bytes", best); S.fd_tx = open_ro(p);
    snprintf(p, sizeof p, "/sys/class/net/%s/wireless", best); S.wireless = access(p, F_OK) == 0;
}

static void read_net(double dt) {
    if (S.tick % 5 == 0) detect_iface();
    S.rx = S.tx = 0;
    if (S.fd_rx >= 0) {
        unsigned long long r = rd_u64(S.fd_rx), t = rd_u64(S.fd_tx);
        if (S.prx && r >= S.prx) S.rx = (r - S.prx) * 8.0 / dt;
        if (S.ptx && t >= S.ptx) S.tx = (t - S.ptx) * 8.0 / dt;
        S.prx = r; S.ptx = t;
    }
    hist_push(&S.rx_h, S.rx); hist_push(&S.tx_h, S.tx);

    S.wifi_q = -1;
    if (S.wireless && S.fd_wifi >= 0) {
        char buf[1024], key[40];
        rd(S.fd_wifi, buf, sizeof buf);
        snprintf(key, sizeof key, "%s:", S.iface);
        char *p = strstr(buf, key);
        if (p) { /* "wlo1: 0000   54.  -56. ..." — parser independente de locale */
            p += strlen(key);
            strtoul(p, &p, 16);                       /* status */
            char *e; double q = g_ascii_strtod(p, &e);
            if (e != p) {
                p = e + (*e == '.'); double lv = g_ascii_strtod(p, &e);
                S.wifi_q = (int)(q * 100 / 70); if (S.wifi_q > 100) S.wifi_q = 100;
                S.wifi_dbm = (int)lv;
            }
        }
    }
}

/* Latência: connect() TCP não-bloqueante, sem threads e sem root. */
static void probe_push(int ok, float ms) {
    S.pok[S.phead] = ok; S.pms[S.phead] = ms;
    S.phead = (S.phead + 1) % NPROBE; if (S.pn < NPROBE) S.pn++;
}
static gboolean probe_cb(gint fd, GIOCondition c, gpointer d) {
    (void)c; (void)d;
    int err = 0; socklen_t l = sizeof err;
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &l);
    probe_push(err == 0 || err == ECONNREFUSED, (g_get_monotonic_time() - S.probe_t0) / 1000.f);
    close(fd); S.probe_fd = -1; S.probe_src = 0;
    return G_SOURCE_REMOVE;
}
static void probe_start(void) {
    if (S.probe_fd >= 0) { /* a anterior não respondeu em 2 s: perdida */
        g_source_remove(S.probe_src); close(S.probe_fd);
        S.probe_fd = -1; S.probe_src = 0; probe_push(0, 0);
    }
    if (!S.iface[0]) return;
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(PROBE_PORT)};
    inet_pton(AF_INET, PROBE_IP, &a.sin_addr);
    S.probe_t0 = g_get_monotonic_time();
    if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) { probe_push(1, 0.1f); close(fd); return; }
    if (errno != EINPROGRESS) { probe_push(0, 0); close(fd); return; }
    S.probe_fd = fd;
    S.probe_src = g_unix_fd_add(fd, G_IO_OUT | G_IO_ERR | G_IO_HUP, probe_cb, NULL);
}
/* latência média (últimas 5 ok), jitter e perda em % */
static void probe_stats(float *lat, float *jit, float *loss) {
    int ok = 0, fail = 0, nl = 0, nj = 0; float sl = 0, sj = 0, prev = -1;
    for (int i = S.pn - 1; i >= 0; i--) {
        int k = (S.phead - S.pn + i + NPROBE) % NPROBE;
        if (!S.pok[k]) { fail++; continue; }
        ok++;
        if (nl < 5) { sl += S.pms[k]; nl++; }
        if (prev >= 0) { sj += fabsf(prev - S.pms[k]); nj++; }
        prev = S.pms[k];
    }
    *lat = nl ? sl / nl : -1;
    *jit = nj ? sj / nj : -1;
    *loss = (ok + fail) ? 100.f * fail / (ok + fail) : -1;
}

/* --------------------- Teste de velocidade ------------------------ */
typedef struct { int state; double val; } StMsg;
static gboolean st_apply(gpointer p) {
    StMsg *m = p;
    if (m->state == 2) S.st_down = m->val;
    if (m->state == 3) S.st_up = m->val;
    S.st_state = m->state;
    g_free(m);
    gtk_widget_queue_draw(S.area);
    return G_SOURCE_REMOVE;
}
static void st_post(int state, double val) {
    StMsg *m = g_new(StMsg, 1); m->state = state; m->val = val; g_idle_add(st_apply, m);
}
static double run_speed(const char *cmd) {
    FILE *f = popen(cmd, "re"); if (!f) return 0;
    char b[64] = "";
    if (!fgets(b, sizeof b, f)) b[0] = 0;
    pclose(f);
    return g_ascii_strtod(b, NULL) * 8.0; /* bytes/s -> bits/s */
}
static gpointer st_thread(gpointer d) {
    (void)d;
    st_post(2, run_speed("curl -s -o /dev/null --max-time 12 -w '%{speed_download}' '" ST_DOWN_URL "'"));
    st_post(3, run_speed("head -c 10000000 /dev/zero | curl -s -o /dev/null --max-time 12 "
                         "-w '%{speed_upload}' --data-binary @- '" ST_UP_URL "'"));
    return NULL;
}

/* ------------------------- Próprio app ---------------------------- */
static void read_self(double dt) {
    char buf[1024];
    if (rd(S.fd_self, buf, sizeof buf) > 0) {
        char *p = strrchr(buf, ')');
        unsigned long long ut = 0, st = 0;
        if (p && sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &st) == 2) {
            if (S.pself) S.self_cpu = (float)((ut + st - S.pself) / (double)S.clk / dt * 100);
            S.pself = ut + st;
        }
    }
    if (rd(S.fd_selfm, buf, sizeof buf) > 0) {
        unsigned long long size, res;
        if (sscanf(buf, "%llu %llu", &size, &res) == 2) S.self_mb = res * S.page / 1048576.f;
    }
    FILE *f = fopen("/proc/uptime", "re");
    if (f) { if (fscanf(f, "%lf", &S.uptime_s) != 1) S.uptime_s = 0; fclose(f); }
}

/* ---------------------------- Ciclo ------------------------------- */
static gboolean tick(gpointer d) {
    (void)d;
    gint64 now = g_get_monotonic_time();
    double dt = S.last_t ? (now - S.last_t) / 1e6 : 1.0;
    S.last_t = now;
    if (S.tick % PROC_EVERY == 0) scan_procs();
    if (S.tick % DRM_EVERY == 0) drm_discover();
    drm_sample();
    read_cpu(); read_mem(); read_gpus(); read_net(dt);
    if (S.tick % 2 == 0) probe_start();
    if (S.tick % 5 == 0) read_self(dt * 5);
    S.tick++;
    if (gtk_widget_get_mapped(S.area)) gtk_widget_queue_draw(S.area);
    return G_SOURCE_CONTINUE;
}

/* ---------------------------- Desenho ----------------------------- */
static void col(cairo_t *cr, Col c, double a) { cairo_set_source_rgba(cr, c.r, c.g, c.b, a); }
static Col level_col(double pct, double warn, double crit) {
    return pct < warn ? GREEN : pct < crit ? YELLOW : RED;
}
/* texto do estado, com os mesmos limites usados na cor (level_col) */
static const char *level_txt(double pct, double warn, double crit) {
    return pct < warn / 2 ? "Tranquilo" : pct < warn ? "Moderado" : pct < crit ? "Alto" : "Muito alto";
}

static void rrect(cairo_t *cr, double x, double y, double w, double h, double r) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);
}
static void card(cairo_t *cr, double x, double y, double w, double h) {
    rrect(cr, x, y, w, h, 14); col(cr, CARD, 1); cairo_fill(cr);
}
static void font(cairo_t *cr, double size, int bold) {
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                           bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
}
/* align: 0 esquerda, 1 centro, 2 direita. Retorna a largura do texto. */
static double text(cairo_t *cr, const char *s, double x, double y, double size, int bold, Col c, int align) {
    font(cr, size, bold);
    cairo_text_extents_t e; cairo_text_extents(cr, s, &e);
    if (align) x -= align == 1 ? e.x_advance / 2 : e.x_advance;
    col(cr, c, 1); cairo_move_to(cr, x, y); cairo_show_text(cr, s);
    return e.x_advance;
}

static void ring(cairo_t *cr, double cx, double cy, double r, double pct, Col c) {
    cairo_new_path(cr);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, r * 0.2);
    col(cr, TRACK, 1); cairo_arc(cr, cx, cy, r, 0, 2 * G_PI); cairo_stroke(cr);
    if (pct > 0.3) {
        col(cr, c, 1);
        cairo_arc(cr, cx, cy, r, -G_PI / 2, -G_PI / 2 + 2 * G_PI * fmin(pct, 100) / 100);
        cairo_stroke(cr);
    }
}
static void gauge(cairo_t *cr, double cx, double cy, double r, double pct, Col c, const char *label) {
    char b[16];
    ring(cr, cx, cy, r, pct, c);
    snprintf(b, sizeof b, "%.0f%%", pct);
    text(cr, b, cx, cy + r * 0.15, r * 0.48, 1, TXT, 1);
    text(cr, label, cx, cy + r * 0.48, r > 40 ? 11 : 9, 0, DIM, 1);
}

static void plot(cairo_t *cr, const Hist *h, double x, double y, double w, double hh, double maxv, Col c) {
    if (h->n < 2 || maxv <= 0) return;
    double step = w / (HIST - 1), x0 = x + w - (h->n - 1) * step;
    cairo_move_to(cr, x0, y + hh);
    for (int i = 0; i < h->n; i++)
        cairo_line_to(cr, x0 + i * step, y + hh - hh * fmin(hist_get(h, i) / maxv, 1));
    cairo_line_to(cr, x + w, y + hh); cairo_close_path(cr);
    col(cr, c, .18); cairo_fill_preserve(cr);
    cairo_new_path(cr);
    for (int i = 0; i < h->n; i++)
        cairo_line_to(cr, x0 + i * step, y + hh - hh * fmin(hist_get(h, i) / maxv, 1));
    cairo_set_line_width(cr, 1.6); cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    col(cr, c, 1); cairo_stroke(cr);
}
static void plot_bg(cairo_t *cr, double x, double y, double w, double h) {
    rrect(cr, x, y, w, h, 6); col(cr, BG, .55); cairo_fill(cr);
    cairo_set_line_width(cr, 1); col(cr, TRACK, .6);
    for (int i = 1; i < 4; i++) {
        double yy = floor(y + h * i / 4) + .5;
        cairo_move_to(cr, x + 4, yy); cairo_line_to(cr, x + w - 4, yy);
    }
    cairo_stroke(cr);
}
static void bar(cairo_t *cr, double x, double y, double w, double h, double pct, Col c) {
    rrect(cr, x, y, w, h, h / 2); col(cr, TRACK, 1); cairo_fill(cr);
    if (pct > 0) { rrect(cr, x, y, fmax(h, w * fmin(pct, 100) / 100), h, h / 2); col(cr, c, 1); cairo_fill(cr); }
}
static void pill(cairo_t *cr, const char *s, double x, double ybase, double size, Col c, double alpha, double *rect) {
    font(cr, size, 1);
    cairo_text_extents_t e; cairo_text_extents(cr, s, &e);
    double w = e.x_advance + 20, h = size + 11, y = ybase - size - 3;
    rrect(cr, x, y, w, h, h / 2); col(cr, c, alpha); cairo_fill(cr);
    text(cr, s, x + 10, ybase, size, 1, alpha > .5 ? BG : c, 0);
    if (rect) { rect[0] = x; rect[1] = y; rect[2] = w; rect[3] = h; }
}

static void fmt_bits(char *b, size_t n, double bps) {
    if (bps < 1e3) snprintf(b, n, "%.0f b/s", bps);
    else if (bps < 1e6) snprintf(b, n, "%.0f Kb/s", bps / 1e3);
    else if (bps < 1e9) snprintf(b, n, "%.1f Mb/s", bps / 1e6);
    else snprintf(b, n, "%.2f Gb/s", bps / 1e9);
}
static void fmt_mb(char *b, size_t n, double mb) {
    if (mb >= 1024) snprintf(b, n, "%.1f GB", mb / 1024); else snprintf(b, n, "%.0f MB", mb);
}

/* ---- seções: cada uma desenha um cartão em (X, Y) com largura Wc ---- */
static void draw_cpu(cairo_t *cr, double X, double Y, double Wc) {
    char b[96];
    double h = H_CPU, rx = X + 146, rw = X + Wc - 16 - rx;
    card(cr, X, Y, Wc, h);
    Col cc = level_col(S.cpu, 60, 85);
    gauge(cr, X + 70, Y + h / 2, 52, S.cpu, cc, "CPU");
    text(cr, "Processador", rx, Y + 28, 15, 1, TXT, 0);
    text(cr, level_txt(S.cpu, 60, 85), X + Wc - 16, Y + 28, 13, 1, cc, 2);
    if (S.fd_temp >= 0) snprintf(b, sizeof b, "%d núcleos  ·  %.0f °C", S.ncpu, S.temp);
    else snprintf(b, sizeof b, "%d núcleos", S.ncpu);
    text(cr, b, rx, Y + 47, 11.5, 0, S.temp >= 85 ? RED : DIM, 0);
    plot_bg(cr, rx, Y + 58, rw, 70);
    plot(cr, &S.cpu_h, rx, Y + 58, rw, 70, 100, cc);
    double by = Y + 140, bh = 40, gap = S.ncpu > 32 ? 1 : 3;
    double bw = (rw - gap * (S.ncpu - 1)) / fmax(S.ncpu, 1);
    for (int i = 0; i < S.ncpu; i++) {
        double bx = rx + i * (bw + gap), v = fmin(S.core[i], 100);
        rrect(cr, bx, by, bw, bh, fmin(3, bw / 2)); col(cr, TRACK, 1); cairo_fill(cr);
        if (v > 1) {
            rrect(cr, bx, by + bh * (1 - v / 100), bw, bh * v / 100, fmin(3, bw / 2));
            col(cr, level_col(v, 60, 85), 1); cairo_fill(cr);
        }
    }
    text(cr, "uso por núcleo", rx, by + bh + 12, 9.5, 0, DIM, 0);
}

static void draw_ram(cairo_t *cr, double X, double Y, double Wc) {
    char b[96];
    double h = H_RAM, rx = X + 146, rw = X + Wc - 16 - rx;
    card(cr, X, Y, Wc, h);
    Col mc = level_col(S.mem_pct, 70, 90);
    gauge(cr, X + 70, Y + h / 2, 52, S.mem_pct, mc, "RAM");
    text(cr, "Memória RAM", rx, Y + 28, 15, 1, TXT, 0);
    text(cr, level_txt(S.mem_pct, 70, 90), X + Wc - 16, Y + 28, 13, 1, mc, 2);
    snprintf(b, sizeof b, "%.1f de %.1f GiB em uso  ·  %.1f GiB livre", S.mem_used, S.mem_total, S.mem_avail);
    text(cr, b, rx, Y + 47, 11.5, 0, DIM, 0);
    plot_bg(cr, rx, Y + 58, rw, 60);
    plot(cr, &S.mem_h, rx, Y + 58, rw, 60, 100, mc);
    if (S.swap_total > 0) {
        double sp = 100 * S.swap_used / S.swap_total;
        snprintf(b, sizeof b, "Swap  %.1f / %.1f GiB", S.swap_used, S.swap_total);
        text(cr, b, rx, Y + 140, 11, 0, DIM, 0);
        bar(cr, rx, Y + 148, rw, 8, sp, level_col(sp, 50, 80));
    } else text(cr, "Swap desativada", rx, Y + 148, 11, 0, DIM, 0);
}

static double gpu_height(void) { return S.ngpu ? 44 + S.ngpu * 88 : 0; }

static void draw_gpu(cairo_t *cr, double X, double Y, double Wc) {
    char b[128];
    card(cr, X, Y, Wc, gpu_height());
    text(cr, "Placa de vídeo (GPU)", X + 16, Y + 28, 15, 1, TXT, 0);
    for (int i = 0; i < S.ngpu; i++) {
        Gpu *g = &S.gpu[i];
        double ry = Y + 40 + i * 88, cx = X + 54, cy = ry + 44, tx = X + 104, tw = X + Wc - 16 - tx;
        if (i) { cairo_set_line_width(cr, 1); col(cr, TRACK, .7);
                 cairo_move_to(cr, X + 16, ry + .5); cairo_line_to(cr, X + Wc - 16, ry + .5); cairo_stroke(cr); }
        Col gc = level_col(g->busy, 60, 85);
        if (!g->active) {
            ring(cr, cx, cy, 32, 0, DIM);
            text(cr, "off", cx, cy + 5, 13, 1, DIM, 1);
        } else if (g->has_busy) gauge(cr, cx, cy, 32, g->busy, gc, "uso");
        else { ring(cr, cx, cy, 32, 100, GREEN); text(cr, "ligada", cx, cy + 4, 11, 1, GREEN, 1); }

        double nw = text(cr, g->name, tx, ry + 24, 13, 1, TXT, 0);
        if (g->tag) pill(cr, g->tag, tx + nw + 8, ry + 23, 9.5, DIM, .18, NULL);

        if (!g->active) {
            text(cr, "Desligada — economizando energia", tx, ry + 44, 11.5, 0, DIM, 0);
            text(cr, "Liga sozinha quando um jogo ou app pesado precisa.", tx, ry + 62, 10.5, 0, DIM, 0);
            continue;
        }
        b[0] = 0;
        if (g->kind == GK_AMDGPU && g->vtotal > 0)
            snprintf(b, sizeof b, "VRAM %.1f / %.1f GiB", g->vused, g->vtotal);
        if (g->freq > 0) {
            size_t l = strlen(b);
            if (g->maxfreq) snprintf(b + l, sizeof b - l, "%s%d de %d MHz", l ? "  ·  " : "", g->freq, g->maxfreq);
            else snprintf(b + l, sizeof b - l, "%s%d MHz", l ? "  ·  " : "", g->freq);
        } else if (g->has_busy && g->busy < 1 && !b[0]) strcpy(b, "Ociosa");
        if (g->fd_temp >= 0 && g->temp > 0) {
            size_t l = strlen(b);
            snprintf(b + l, sizeof b - l, "%s%.0f °C", l ? "  ·  " : "", g->temp);
        }
        if (!b[0]) strcpy(b, "Ligada");
        text(cr, b, tx, ry + 42, 11.5, 0, DIM, 0);
        if (g->has_busy) {
            plot_bg(cr, tx, ry + 50, tw, 30);
            plot(cr, &g->h, tx, ry + 50, tw, 30, 100, ORANGE);
        } else if (g->kind == GK_NVIDIA)
            text(cr, "O driver NVIDIA não expõe o uso sem o nvidia-smi.", tx, ry + 62, 10.5, 0, DIM, 0);
        else text(cr, "Este driver não informa a % de uso.", tx, ry + 62, 10.5, 0, DIM, 0);
    }
}

static void draw_net(cairo_t *cr, double X, double Y, double Wc) {
    char b[128], b2[64];
    double h = H_NET, x = X + 16, iw = Wc - 32;
    card(cr, X, Y, Wc, h);
    double tw = text(cr, "Rede", x, Y + 28, 15, 1, TXT, 0);
    if (S.iface[0]) snprintf(b, sizeof b, "%s  ·  %s", S.wireless ? "Wi-Fi" : "Cabo", S.iface);
    else snprintf(b, sizeof b, "sem conexão");
    text(cr, b, x + tw + 10, Y + 28, 11.5, 0, S.iface[0] ? DIM : RED, 0);
    if (S.wifi_q >= 0) { /* ícone de sinal */
        int bars = S.wifi_q >= 75 ? 4 : S.wifi_q >= 50 ? 3 : S.wifi_q >= 25 ? 2 : 1;
        Col sc = bars >= 3 ? GREEN : bars == 2 ? YELLOW : RED;
        double sx = x + iw - 26;
        for (int i = 0; i < 4; i++) {
            double bh = 5 + i * 4;
            rrect(cr, sx + i * 7, Y + 30 - bh, 5, bh, 1.5);
            col(cr, i < bars ? sc : TRACK, 1); cairo_fill(cr);
        }
        snprintf(b, sizeof b, "sinal %d%% (%d dBm)", S.wifi_q, S.wifi_dbm);
        text(cr, b, sx - 8, Y + 28, 11.5, 0, DIM, 2);
    }

    text(cr, "↓ Download agora", x, Y + 58, 11.5, 0, DIM, 0);
    text(cr, "↑ Upload agora", x + iw / 2, Y + 58, 11.5, 0, DIM, 0);
    fmt_bits(b, sizeof b, S.rx); text(cr, b, x, Y + 86, 24, 1, CYAN, 0);
    fmt_bits(b, sizeof b, S.tx); text(cr, b, x + iw / 2, Y + 86, 24, 1, PURPLE, 0);

    double gmax = fmax(fmax(hist_max(&S.rx_h), hist_max(&S.tx_h)) * 1.15, 1e5);
    plot_bg(cr, x, Y + 98, iw, 78);
    plot(cr, &S.rx_h, x, Y + 98, iw, 78, gmax, CYAN);
    plot(cr, &S.tx_h, x, Y + 98, iw, 78, gmax, PURPLE);
    fmt_bits(b2, sizeof b2, gmax);
    snprintf(b, sizeof b, "escala: %s", b2);
    text(cr, b, x + iw - 6, Y + 110, 9.5, 0, DIM, 2);

    float lat, jit, loss;
    probe_stats(&lat, &jit, &loss);
    double cwid = iw / 4, my = Y + 198;
    const char *lbl[] = {"Latência", "Variação (jitter)", "Perda de pacotes", "Qualidade"};
    for (int i = 0; i < 4; i++) text(cr, lbl[i], x + cwid * i, my, 10.5, 0, DIM, 0);
    my += 22;
    if (lat >= 0) snprintf(b, sizeof b, "%.0f ms", lat); else strcpy(b, "—");
    text(cr, b, x, my, 17, 1, lat < 0 ? DIM : level_col(lat, 60, 120), 0);
    if (jit >= 0) snprintf(b, sizeof b, "%.0f ms", jit); else strcpy(b, "—");
    text(cr, b, x + cwid, my, 17, 1, jit < 0 ? DIM : level_col(jit, 10, 30), 0);
    if (loss >= 0) snprintf(b, sizeof b, "%.0f %%", loss); else strcpy(b, "—");
    text(cr, b, x + cwid * 2, my, 17, 1, loss < 0 ? DIM : level_col(loss, 1, 5), 0);
    { /* nota de qualidade 0–100 */
        const char *q = "Medindo…"; Col qc = DIM;
        if (!S.iface[0]) { q = "Offline"; qc = RED; }
        else if (lat >= 0 || loss >= 100) {
            double sc = 100;
            if (lat >= 0) sc -= fmin(fmax(lat - 20, 0) * 0.35, 40);
            if (jit >= 0) sc -= fmin(jit * 1.0, 30);
            if (loss > 0) sc -= fmin(loss * 4, 60);
            if (S.wifi_q >= 0 && S.wifi_q < 40) sc -= 10;
            if (sc >= 85) { q = "Excelente"; qc = GREEN; }
            else if (sc >= 65) { q = "Boa"; qc = GREEN; }
            else if (sc >= 40) { q = "Regular"; qc = YELLOW; }
            else { q = "Ruim"; qc = RED; }
        }
        pill(cr, q, x + cwid * 3, my, 13, qc, .2, NULL);
    }

    S.bx = x; S.by = Y + 246; S.bw = 172; S.bh = 36;
    int busy = S.st_state == 1 || S.st_state == 2;
    rrect(cr, S.bx, S.by, S.bw, S.bh, 10); col(cr, busy ? TRACK : CYAN, busy ? 1 : .9); cairo_fill(cr);
    text(cr, busy ? "Testando…" : "Testar velocidade", S.bx + S.bw / 2, S.by + 23, 13, 1, busy ? DIM : BG, 1);
    double tx = S.bx + S.bw + 14, ty = S.by + 15;
    switch (S.st_state) {
    case 0:
        text(cr, "Mede a velocidade máxima da", tx, ty, 10.5, 0, DIM, 0);
        text(cr, "sua internet (usa ≈35 MB)", tx, ty + 15, 10.5, 0, DIM, 0);
        break;
    case 1:
        text(cr, "Medindo download…", tx, ty + 7, 12, 0, CYAN, 0);
        break;
    default:
        if (S.st_down > 0) fmt_bits(b2, sizeof b2, S.st_down); else strcpy(b2, "falhou");
        snprintf(b, sizeof b, "↓ %s", b2); text(cr, b, tx, ty, 13, 1, CYAN, 0);
        if (S.st_state == 2) strcpy(b, "↑ medindo upload…");
        else { if (S.st_up > 0) fmt_bits(b2, sizeof b2, S.st_up); else strcpy(b2, "falhou");
               snprintf(b, sizeof b, "↑ %s", b2); }
        text(cr, b, tx, ty + 18, 13, 1, PURPLE, 0);
    }
}

static void draw_proc(cairo_t *cr, double X, double Y, double Wc, double h) {
    char b[64], b2[32];
    double x = X + 16, iw = Wc - 32;
    card(cr, X, Y, Wc, h);
    double tw = text(cr, "Processos", x, Y + 28, 15, 1, TXT, 0);
    snprintf(b, sizeof b, "%d em execução", S.nproc);
    text(cr, b, x + tw + 10, Y + 28, 11.5, 0, DIM, 0);
    /* abas de ordenação: Memória | CPU (alinhadas à direita) */
    font(cr, 11, 1);
    cairo_text_extents_t e; cairo_text_extents(cr, "Memória", &e);
    double rw = e.x_advance + 20;
    pill(cr, "Memória", x + iw - rw, Y + 27, 11, S.psort ? PURPLE : DIM, S.psort ? .9 : .15, S.t_ram);
    cairo_text_extents(cr, "CPU", &e);
    pill(cr, "CPU", x + iw - rw - 6 - (e.x_advance + 20), Y + 27, 11, S.psort ? DIM : GREEN,
         S.psort ? .15 : .9, S.t_cpu);

    int rows = (int)((h - 56) / ROW_H);
    if (rows > S.ngrp) rows = S.ngrp;
    double topv = 0;
    if (rows > 0) topv = S.psort ? S.top[0]->mb : S.top[0]->cpu;
    double maxv = S.psort ? fmax(topv, 1) : fmax(topv, 5);
    double nx = x, bx0 = x + iw * 0.42, bw = iw * 0.30, vx = x + iw - 62, sx = x + iw;
    for (int i = 0; i < rows; i++) {
        Grp *g = S.top[i];
        double ry = Y + 56 + i * ROW_H;
        double nwid = text(cr, g->name, nx, ry + 12, 12, 0, TXT, 0);
        if (g->count > 1) { snprintf(b, sizeof b, "×%d", g->count); text(cr, b, nx + nwid + 5, ry + 12, 10, 0, DIM, 0); }
        double v = S.psort ? g->mb : g->cpu;
        Col c = S.psort ? level_col(100 * g->mb / 1024 / fmax(S.mem_total, 0.1), 15, 30)
                        : level_col(g->cpu, 25, 50);
        bar(cr, bx0, ry + 4, bw, 8, 100 * v / maxv, c);
        snprintf(b2, sizeof b2, "%.1f%%", g->cpu);
        fmt_mb(b, sizeof b, g->mb);
        text(cr, S.psort ? b : b2, vx, ry + 12, 12, 1, c, 2);
        text(cr, S.psort ? b2 : b, sx, ry + 12, 11, 0, DIM, 2);
    }
    if (rows <= 0) text(cr, "Lendo processos…", x, Y + 70, 11.5, 0, DIM, 0);
}

/* ----------------------------- Layout ----------------------------- */
typedef struct { int two; double colw, proc_h, total; } Layout;
static Layout layout(double W) {
    Layout L;
    double hg = gpu_height(), left = H_CPU + GAP + H_RAM + (hg ? GAP + hg : 0);
    L.two = W >= 2 * COLMIN + 3 * P;
    if (L.two) {
        L.colw = (W - 3 * P) / 2;
        L.proc_h = fmax(left - H_NET - GAP, 56 + 5 * ROW_H);
        L.total = P + H_HEAD + fmax(left, H_NET + GAP + L.proc_h) + 34;
    } else {
        L.colw = W - 2 * P;
        L.proc_h = 56 + 8 * ROW_H;
        L.total = P + H_HEAD + left + GAP + H_NET + GAP + L.proc_h + 34;
    }
    return L;
}

static gboolean on_draw(GtkWidget *w, cairo_t *cr, gpointer d) {
    (void)d;
    char b[128];
    double W = gtk_widget_get_allocated_width(w);
    Layout L = layout(W);
    col(cr, BG, 1); cairo_paint(cr);

    double y = P;
    text(cr, "Monitor de Recursos", P + 2, y + 20, 19, 1, TXT, 0);
    int up = (int)S.uptime_s;
    snprintf(b, sizeof b, "ligado há %dh %02dmin", up / 3600, up / 60 % 60);
    text(cr, b, W - P - 2, y + 19, 11.5, 0, DIM, 2);
    y += H_HEAD;

    double x2 = L.two ? 2 * P + L.colw : P, y2;
    double yl = y;
    draw_cpu(cr, P, yl, L.colw); yl += H_CPU + GAP;
    draw_ram(cr, P, yl, L.colw); yl += H_RAM + GAP;
    if (S.ngpu) { draw_gpu(cr, P, yl, L.colw); yl += gpu_height() + GAP; }
    y2 = L.two ? y : yl;
    draw_net(cr, x2, y2, L.colw); y2 += H_NET + GAP;
    draw_proc(cr, x2, y2, L.colw, L.proc_h); y2 += L.proc_h + GAP;

    snprintf(b, sizeof b, "Este app usa %.1f%% de CPU e %.0f MB de RAM", S.self_cpu, S.self_mb);
    text(cr, b, W / 2, fmax(yl, y2) + 10, 10.5, 0, DIM, 1);
    return TRUE;
}

/* a altura da área depende da largura (1 ou 2 colunas) */
static void on_alloc(GtkWidget *w, GdkRectangle *a, gpointer d) {
    (void)w; (void)d;
    int need = (int)layout(a->width).total, cur;
    gtk_widget_get_size_request(S.area, NULL, &cur);
    if (need != cur) gtk_widget_set_size_request(S.area, (int)COLMIN, need);
}

static int in_rect(const double *r, double x, double y) {
    return x >= r[0] && x <= r[0] + r[2] && y >= r[1] && y <= r[1] + r[3];
}
static gboolean on_click(GtkWidget *w, GdkEventButton *e, gpointer d) {
    (void)w; (void)d;
    if (e->button != 1) return FALSE;
    double br[4] = {S.bx, S.by, S.bw, S.bh};
    if (S.st_state != 1 && S.st_state != 2 && in_rect(br, e->x, e->y)) {
        S.st_state = 1; S.st_down = S.st_up = 0;
        g_thread_unref(g_thread_new("speedtest", st_thread, NULL));
    } else if (in_rect(S.t_cpu, e->x, e->y)) { S.psort = 0; sort_groups(); }
    else if (in_rect(S.t_ram, e->x, e->y)) { S.psort = 1; sort_groups(); }
    else return FALSE;
    gtk_widget_queue_draw(S.area);
    return TRUE;
}

int main(int argc, char **argv) {
    gtk_init(&argc, &argv);
    g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", TRUE, NULL);

    S.clk = sysconf(_SC_CLK_TCK); S.page = sysconf(_SC_PAGESIZE);
    S.fd_rx = S.fd_tx = S.probe_fd = -1;
    S.fd_stat = open_ro("/proc/stat");
    S.fd_mem = open_ro("/proc/meminfo");
    S.fd_wifi = open_ro("/proc/net/wireless");
    S.fd_self = open_ro("/proc/self/stat");
    S.fd_selfm = open_ro("/proc/self/statm");
    find_temp_sensor();
    find_gpus();

    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Monitor de Recursos");
    gtk_window_set_icon_name(GTK_WINDOW(win), "monitor-recursos");
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    S.area = gtk_drawing_area_new();
    gtk_widget_add_events(S.area, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(S.area, "draw", G_CALLBACK(on_draw), NULL);
    g_signal_connect(S.area, "button-press-event", G_CALLBACK(on_click), NULL);
    g_signal_connect(scroll, "size-allocate", G_CALLBACK(on_alloc), NULL);
    gtk_container_add(GTK_CONTAINER(scroll), S.area);
    gtk_container_add(GTK_CONTAINER(win), scroll);

    /* tamanho inicial: duas colunas se couber na tela */
    GdkRectangle mon = {0, 0, 1280, 800};
    GdkMonitor *m = gdk_display_get_primary_monitor(gdk_display_get_default());
    if (!m) m = gdk_display_get_monitor(gdk_display_get_default(), 0);
    if (m) gdk_monitor_get_workarea(m, &mon);
    int ww = (int)(2 * COLMIN + 3 * P) + 20;
    if (ww > mon.width) ww = (int)(COLMIN + 2 * P);
    int wh = (int)layout(ww).total;
    if (wh > mon.height - 60) wh = mon.height - 60;
    gtk_widget_set_size_request(S.area, (int)COLMIN, wh);
    gtk_window_set_default_size(GTK_WINDOW(win), ww, wh);

    tick(NULL); read_self(1);
    g_timeout_add_seconds(1, tick, NULL);
    gtk_widget_show_all(win);
    gtk_main();
    return 0;
}
