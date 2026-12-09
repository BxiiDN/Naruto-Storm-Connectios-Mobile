/*
 * VFS runtime: memetakan path Windows guest ke file host.
 *
 *   C:\Game\<rel> atau path relatif  → baca: save/gamedir (tulisan sebelumnya) → mod (terakhir menang) → folder game
 *                                      tulis: save/gamedir/<rel>   (folder game TIDAK pernah ditulisi)
 *   C:\Users\Player\<rel>            → save/profile/<rel>   (Documents/AppData game → profil save launcher)
 *   lainnya                          → ditolak
 *
 * Pencarian tidak peka huruf besar/kecil seperti Windows, walaupun penyimpanan host peka huruf.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "rt_internal.h"

#define MAX_MODS 256

static char g_game[PATH_MAX];
static char g_save[PATH_MAX];
static char g_mods[MAX_MODS][PATH_MAX];
static int g_nmods;

static void trim_slash(char* p) { size_t n = strlen(p); while (n > 1 && p[n - 1] == '/') p[--n] = 0; }

int nscm_vfs_init(const nscm_runtime_config* cfg) {
    if (!cfg->game_root || !cfg->save_dir) return -1;
    snprintf(g_game, sizeof g_game, "%s", cfg->game_root); trim_slash(g_game);
    snprintf(g_save, sizeof g_save, "%s", cfg->save_dir); trim_slash(g_save);
    g_nmods = 0;
    for (int i = 0; i < cfg->mod_count && i < MAX_MODS; i++) {
        snprintf(g_mods[g_nmods], PATH_MAX, "%s", cfg->mod_dirs[i]);
        trim_slash(g_mods[g_nmods]);
        g_nmods++;
    }
    struct stat st;
    if (stat(g_game, &st) != 0 || !S_ISDIR(st.st_mode)) { nscm_log("VFS: folder game tidak ada: %s", g_game); return -1; }
    mkdir(g_save, 0700);
    return 0;
}

/* Normalisasi: '\' → '/', buang prefix \\?\, gabungkan '//' , tolak '..'. Hasil huruf asli. */
static int normalize(const char* in, char* out, size_t outlen) {
    char tmp[PATH_MAX];
    size_t j = 0;
    const char* p = in;
    if (!strncmp(p, "\\\\?\\", 4) || !strncmp(p, "\\\\.\\", 4)) p += 4;
    for (; *p && j + 1 < sizeof tmp; p++) {
        char ch = *p == '\\' ? '/' : *p;
        if (ch == '/' && j && tmp[j - 1] == '/') continue;
        tmp[j++] = ch;
    }
    tmp[j] = 0;
    /* buang segmen "." dan tolak ".." */
    char* save = NULL;
    char work[PATH_MAX];
    snprintf(work, sizeof work, "%s", tmp);
    out[0] = 0;
    size_t o = 0;
    int first = 1;
    int absolute = work[0] == '/';
    for (char* tok = strtok_r(work, "/", &save); tok; tok = strtok_r(NULL, "/", &save)) {
        if (!strcmp(tok, ".")) continue;
        if (!strcmp(tok, "..")) return -EACCES;
        int w = snprintf(out + o, outlen - o, "%s%s", (first && !absolute) ? "" : "/", tok);
        if (w < 0 || (size_t)w >= outlen - o) return -ENAMETOOLONG;
        o += (size_t)w;
        first = 0;
    }
    return 0;
}

static int prefix_ci(const char* s, const char* pre) {
    size_t n = strlen(pre);
    if (strncasecmp(s, pre, n)) return 0;
    return s[n] == 0 || s[n] == '/';
}

/* Cari rel di bawah root tanpa peka huruf. Mengisi out dengan path host yang ada. */
static int lookup_ci(const char* root, const char* rel, char* out, size_t outlen) {
    char cur[PATH_MAX];
    snprintf(cur, sizeof cur, "%s", root);
    char work[PATH_MAX];
    snprintf(work, sizeof work, "%s", rel);
    char* save = NULL;
    for (char* tok = strtok_r(work, "/", &save); tok; tok = strtok_r(NULL, "/", &save)) {
        char cand[PATH_MAX];
        snprintf(cand, sizeof cand, "%s/%s", cur, tok);
        struct stat st;
        if (stat(cand, &st) == 0) { snprintf(cur, sizeof cur, "%s", cand); continue; }
        DIR* d = opendir(cur);
        if (!d) return -ENOENT;
        struct dirent* e;
        int found = 0;
        while ((e = readdir(d))) {
            if (!strcasecmp(e->d_name, tok)) { snprintf(cand, sizeof cand, "%s/%s", cur, e->d_name); found = 1; break; }
        }
        closedir(d);
        if (!found) return -ENOENT;
        snprintf(cur, sizeof cur, "%s", cand);
    }
    snprintf(out, outlen, "%s", cur);
    return 0;
}

void nscm_vfs_mkdirs_for(const char* host_file) {
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s", host_file);
    for (char* p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = 0; mkdir(tmp, 0700); *p = '/'; }
    }
}

int nscm_vfs_resolve(const char* guest, int write, char* host, size_t hostlen) {
    char n[PATH_MAX];
    int r = normalize(guest, n, sizeof n);
    if (r) return r;
    const char* rel = NULL;
    char gameDir[64], profDir[64];
    snprintf(gameDir, sizeof gameDir, "%s", "C:/Game");
    snprintf(profDir, sizeof profDir, "%s", "C:/Users/Player");
    int profile = 0;
    if (prefix_ci(n, gameDir)) rel = n + strlen(gameDir);
    else if (prefix_ci(n, profDir)) { rel = n + strlen(profDir); profile = 1; }
    else if (!(isalpha((unsigned char)n[0]) && n[1] == ':') && n[0] != '/') rel = n;  /* relatif terhadap folder game */
    else return -EACCES;
    while (*rel == '/') rel++;

    char area[PATH_MAX];
    if (profile) {
        snprintf(area, sizeof area, "%s/profile", g_save);
        if (write) {
            char found[PATH_MAX];
            if (*rel && lookup_ci(area, rel, found, sizeof found) == 0) { snprintf(host, hostlen, "%s", found); return 0; }
            snprintf(host, hostlen, "%s/%s", area, rel);
            return 0;
        }
        if (!*rel) { mkdir(area, 0700); snprintf(host, hostlen, "%s", area); return 0; }
        return lookup_ci(area, rel, host, hostlen);
    }

    /* Area folder game. */
    snprintf(area, sizeof area, "%s/gamedir", g_save);
    if (write) {
        char found[PATH_MAX];
        if (*rel && lookup_ci(area, rel, found, sizeof found) == 0) { snprintf(host, hostlen, "%s", found); return 0; }
        snprintf(host, hostlen, "%s/%s", area, rel);
        return 0;
    }
    if (!*rel) { snprintf(host, hostlen, "%s", g_game); return 0; }
    if (lookup_ci(area, rel, host, hostlen) == 0) return 0;
    for (int i = g_nmods - 1; i >= 0; i--)
        if (lookup_ci(g_mods[i], rel, host, hostlen) == 0) return 0;
    return lookup_ci(g_game, rel, host, hostlen);
}
