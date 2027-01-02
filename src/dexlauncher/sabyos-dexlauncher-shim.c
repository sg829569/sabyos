// sabyOS DexLauncher shim (Hotfix 70) - C, no Python.
//
// DexLauncher starts DexHelper.exe with the running LOCKDOWN Protocol Proton
// wine directly (the wine found in /proc). Proton 11 and newer need the Steam
// Linux Runtime 4 libraries (glibc 2.41); sabyOS is Debian 12 (glibc 2.36),
// so that wine fails with "version 'GLIBC_2.38' not found".
//
// This LD_PRELOAD library catches the exec of Proton's wine and starts the
// same command through the game's Steam Linux Runtime container:
//
//   <runtime>/_v2-entry-point --verb=waitforexitandrun --
//       <proton>/proton runinprefix C:\DexHelper.exe inject <DexPatch.dll>
//
// DexHelper then runs in the same container as the game and can inject the
// DLL. Any other program start passes through unchanged.
//
// Build: ./build.sh (gcc -shared -fPIC). No config files, no network.

#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern char **environ;

static int (*real_execve)(const char *, char *const[], char *const[]);
static int (*real_execv)(const char *, char *const[]);
static int (*real_execvp)(const char *, char *const[]);
static int (*real_execvpe)(const char *, char *const[], char *const[]);
static int (*real_posix_spawn)(pid_t *, const char *, const posix_spawn_file_actions_t *,
                               const posix_spawnattr_t *, char *const[], char *const[]);
static int (*real_posix_spawnp)(pid_t *, const char *, const posix_spawn_file_actions_t *,
                                const posix_spawnattr_t *, char *const[], char *const[]);

static void *lookup(const char *name) { return dlsym(RTLD_NEXT, name); }

__attribute__((constructor)) static void sabyos_dexlauncher_shim_init(void) {
    real_execve = (int (*)(const char *, char *const[], char *const[]))lookup("execve");
    real_execv = (int (*)(const char *, char *const[]))lookup("execv");
    real_execvp = (int (*)(const char *, char *const[]))lookup("execvp");
    real_execvpe = (int (*)(const char *, char *const[], char *const[]))lookup("execvpe");
    real_posix_spawn = (int (*)(pid_t *, const char *, const posix_spawn_file_actions_t *,
                                const posix_spawnattr_t *, char *const[], char *const[]))
        lookup("posix_spawn");
    real_posix_spawnp = (int (*)(pid_t *, const char *, const posix_spawn_file_actions_t *,
                                 const posix_spawnattr_t *, char *const[], char *const[]))
        lookup("posix_spawnp");
}

static int is_dir(const char *p) {
    struct stat st;
    return p && *p && stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int is_file(const char *p) {
    struct stat st;
    return p && *p && stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static int is_exec_file(const char *p) {
    struct stat st;
    return p && *p && stat(p, &st) == 0 && S_ISREG(st.st_mode) && access(p, X_OK) == 0;
}

static const char *base_name(const char *p) {
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static void dir_name(const char *p, char *out, size_t outsz) {
    const char *s = strrchr(p, '/');
    if (!s) {
        out[0] = '\0';
        return;
    }
    size_t n = (size_t)(s - p);
    if (n == 0) n = 1; // "/"
    if (n >= outsz) n = outsz - 1;
    memcpy(out, p, n);
    out[n] = '\0';
}

static int starts_with_ci(const char *s, const char *prefix) {
    while (*prefix) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return 0;
        ++s;
        ++prefix;
    }
    return 1;
}

static int contains_ci(const char *s, const char *needle) {
    size_t n = strlen(needle);
    if (n == 0) return 1;
    for (; *s; ++s) {
        size_t i = 0;
        while (i < n && s[i] &&
               tolower((unsigned char)s[i]) == tolower((unsigned char)needle[i]))
            ++i;
        if (i == n) return 1;
    }
    return 0;
}

static int has_suffix(const char *s, const char *suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && strcmp(s + a - b, suffix) == 0;
}

// ---------------------------------------------------------------------------
// String list and environment helpers (envp: "KEY=value" list)
// ---------------------------------------------------------------------------
static const char *env_lookup(char *const envp[], const char *key) {
    size_t n = strlen(key);
    if (!envp) return NULL;
    for (int i = 0; envp[i]; ++i) {
        if (strncmp(envp[i], key, n) == 0 && envp[i][n] == '=') return envp[i] + n + 1;
    }
    return NULL;
}

struct StrList {
    char **v;
    int n;
    int cap;
};

static void sl_init(struct StrList *l) {
    l->v = NULL;
    l->n = 0;
    l->cap = 0;
}

static int sl_push_raw(struct StrList *l, char *s) {
    if (!s) return -1;
    if (l->n + 2 > l->cap) {
        int cap = l->cap ? l->cap * 2 : 16;
        char **nv = (char **)realloc(l->v, (size_t)cap * sizeof(char *));
        if (!nv) {
            free(s);
            return -1;
        }
        l->v = nv;
        l->cap = cap;
    }
    l->v[l->n++] = s;
    l->v[l->n] = NULL;
    return 0;
}

static int sl_push(struct StrList *l, const char *s) {
    char *d = strdup(s);
    if (!d) return -1;
    return sl_push_raw(l, d);
}

static int sl_push_kv(struct StrList *l, const char *key, const char *value) {
    size_t n = strlen(key) + strlen(value) + 2;
    char *s = (char *)malloc(n);
    if (!s) return -1;
    snprintf(s, n, "%s=%s", key, value);
    return sl_push_raw(l, s);
}

static void sl_free(struct StrList *l) {
    if (!l) return;
    for (int i = 0; i < l->n; ++i) free(l->v[i]);
    free(l->v);
    l->v = NULL;
    l->n = 0;
    l->cap = 0;
}

static void sl_remove(struct StrList *l, const char *key) {
    size_t klen = strlen(key);
    int w = 0;
    for (int i = 0; i < l->n; ++i) {
        if (strncmp(l->v[i], key, klen) == 0 && l->v[i][klen] == '=') {
            free(l->v[i]);
            continue;
        }
        l->v[w++] = l->v[i];
    }
    l->n = w;
    if (l->v) l->v[w] = NULL;
}

static void sl_set(struct StrList *l, const char *key, const char *value) {
    sl_remove(l, key);
    sl_push_kv(l, key, value);
}

// ---------------------------------------------------------------------------
// Proton and Steam Linux Runtime discovery
// ---------------------------------------------------------------------------
static int parse_proton_version(const char *raw) {
    char low[512];
    size_t i = 0;
    for (; raw[i] && i + 1 < sizeof(low); ++i) low[i] = (char)tolower((unsigned char)raw[i]);
    low[i] = '\0';
    char *p = strstr(low, "proton");
    if (!p) return 0;
    p += 6;
    while (*p == ' ' || *p == '-' || *p == '_' || *p == 'v') ++p;
    int v = 0;
    int any = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        any = 1;
        ++p;
    }
    if (any) return v;
    if (strstr(low, "experimental")) return 11;
    return 0;
}

static int proton_major_version(const char *proton_dir, char *script_out, size_t script_sz) {
    char script[PATH_MAX];
    snprintf(script, sizeof(script), "%s/proton", proton_dir);
    if (!is_file(script)) return 0;
    if (script_out) snprintf(script_out, script_sz, "%s", script);
    int v = parse_proton_version(base_name(proton_dir));
    if (v == 0) {
        char verpath[PATH_MAX];
        snprintf(verpath, sizeof(verpath), "%s/version", proton_dir);
        FILE *f = fopen(verpath, "r");
        if (f) {
            char buf[256];
            size_t n = fread(buf, 1, sizeof(buf) - 1, f);
            buf[n] = '\0';
            fclose(f);
            v = parse_proton_version(buf);
        }
    }
    return v;
}

static int find_proton_for_wine(const char *wine_path, char *proton_dir, size_t dir_sz) {
    if (strcmp(base_name(wine_path), "wine") != 0 &&
        strcmp(base_name(wine_path), "wine64") != 0 &&
        strcmp(base_name(wine_path), "wine-preloader") != 0 &&
        strcmp(base_name(wine_path), "wine64-preloader") != 0)
        return 0;
    char dir[PATH_MAX];
    dir_name(wine_path, dir, sizeof(dir));
    for (int i = 0; i < 8 && dir[0]; ++i) {
        char script[PATH_MAX];
        snprintf(script, sizeof(script), "%s/proton", dir);
        if (is_exec_file(script)) {
            snprintf(proton_dir, dir_sz, "%s", dir);
            return 1;
        }
        if (strcmp(dir, "/") == 0) break;
        char up[PATH_MAX];
        dir_name(dir, up, sizeof(up));
        if (!up[0] || strcmp(up, dir) == 0) break;
        snprintf(dir, sizeof(dir), "%s", up);
    }
    return 0;
}

struct Roots {
    char *v[24];
    int n;
};

static void roots_add(struct Roots *r, const char *dir) {
    if (!dir || !*dir || r->n >= 24) return;
    char steamapps[PATH_MAX];
    snprintf(steamapps, sizeof(steamapps), "%s/steamapps", dir);
    if (!is_dir(steamapps)) return;
    for (int i = 0; i < r->n; ++i)
        if (strcmp(r->v[i], dir) == 0) return;
    r->v[r->n] = strdup(dir);
    if (r->v[r->n]) r->n++;
}

static void roots_from_path(struct Roots *r, const char *path) {
    if (!path || !*path) return;
    const char *mark = strstr(path, "/steamapps/");
    if (!mark) return;
    size_t n = (size_t)(mark - path);
    if (n == 0 || n >= PATH_MAX) return;
    char dir[PATH_MAX];
    memcpy(dir, path, n);
    dir[n] = '\0';
    roots_add(r, dir);
}

static void roots_add_list(struct Roots *r, const char *list) {
    if (!list) return;
    const char *start = list;
    while (1) {
        const char *sep = strchr(start, ':');
        size_t n = sep ? (size_t)(sep - start) : strlen(start);
        if (n > 0 && n < PATH_MAX) {
            char part[PATH_MAX];
            memcpy(part, start, n);
            part[n] = '\0';
            size_t plen = strlen(part);
            if (plen > 10 && has_suffix(part, "/steamapps")) part[plen - 10] = '\0';
            roots_add(r, part);
        }
        if (!sep) break;
        start = sep + 1;
    }
}

static void roots_cleanup(struct Roots *r) {
    for (int i = 0; i < r->n; ++i) free(r->v[i]);
    r->n = 0;
}

struct Runtime {
    char dir[PATH_MAX];
    char entry[PATH_MAX];
    char name[64];
    int rank;  // 3 = Steam Linux Runtime 4, 2 = sniper, 1 = soldier, 0 = other
    int score; // -1 = nothing found; 99 = forced
};

static void runtime_add(struct Runtime *best, const char *dir, int proton_major) {
    if (!dir || !*dir || !is_dir(dir)) return;
    char entry[PATH_MAX];
    snprintf(entry, sizeof(entry), "%s/_v2-entry-point", dir);
    if (!is_exec_file(entry)) return;
    const char *bn = base_name(dir);
    const char *name = bn;
    int rank = 0;
    if (contains_ci(bn, "sniper")) {
        name = "sniper";
        rank = 2;
    } else if (contains_ci(bn, "soldier")) {
        name = "soldier";
        rank = 1;
    } else if (contains_ci(bn, "_4") || contains_ci(bn, "runtime4") ||
               contains_ci(bn, "steamrt4")) {
        name = "Steam Linux Runtime 4";
        rank = 3;
    }
    int score;
    if (proton_major >= 11) {
        score = rank == 3 ? 6 : (rank == 2 ? 5 : (rank == 1 ? 4 : 0));
    } else if (proton_major >= 8) {
        score = rank == 2 ? 6 : (rank == 3 ? 5 : (rank == 1 ? 4 : 0));
    } else if (proton_major >= 5) {
        score = rank == 1 ? 6 : (rank == 2 ? 5 : (rank == 3 ? 4 : 0));
    } else {
        score = rank == 3 ? 6 : (rank == 2 ? 5 : (rank == 1 ? 4 : 0));
    }
    if (best->entry[0] == '\0' || score > best->score) {
        snprintf(best->dir, sizeof(best->dir), "%s", dir);
        snprintf(best->entry, sizeof(best->entry), "%s", entry);
        snprintf(best->name, sizeof(best->name), "%s", name);
        best->rank = rank;
        best->score = score;
    }
}

static void scan_runtime_dir(struct Runtime *best, const char *common, int proton_major) {
    DIR *d = opendir(common);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        if (!starts_with_ci(e->d_name, "steamlinuxruntime")) continue;
        char dir[PATH_MAX];
        if (snprintf(dir, sizeof(dir), "%s/%s", common, e->d_name) >= (int)sizeof(dir)) continue;
        runtime_add(best, dir, proton_major);
    }
    closedir(d);
}

// ---------------------------------------------------------------------------
// Build the runtime command for one Proton wine exec
// ---------------------------------------------------------------------------
struct Plan {
    char entry[PATH_MAX];
    char proton_script[PATH_MAX];
    char runtime_dir[PATH_MAX];
    char runtime_name[64];
    char **argv;
    struct StrList env;
};

static void plan_free(struct Plan *p) {
    free(p->argv);
    p->argv = NULL;
    sl_free(&p->env);
}

static void build_clean_env(char *const envp[], struct StrList *out) {
    sl_init(out);
    for (int i = 0; envp && envp[i]; ++i) {
        const char *e = envp[i];
        if (strncmp(e, "LD_PRELOAD=", 11) == 0 || strncmp(e, "LD_AUDIT=", 9) == 0) continue;
        sl_push(out, e);
    }
}

// Returns 1 and fills plan when path is Proton's wine and a runtime exists.
static int build_plan(const char *path, char *const argv[], char *const envp[], struct Plan *plan) {
    memset(plan, 0, sizeof(*plan));
    sl_init(&plan->env);
    if (getenv("SABYOS_DEXLAUNCHER_SHIM_DISABLE") != NULL) return 0;
    if (!path || !argv || !argv[0] || !envp) return 0;

    char proton_dir[PATH_MAX];
    proton_dir[0] = '\0';
    const char *forced_proton = env_lookup(envp, "SABYOS_DEX_PROTON");
    if (forced_proton && *forced_proton) {
        snprintf(proton_dir, sizeof(proton_dir), "%s", forced_proton);
    } else if (!find_proton_for_wine(path, proton_dir, sizeof(proton_dir))) {
        return 0;
    }
    int major = proton_major_version(proton_dir, plan->proton_script, sizeof(plan->proton_script));
    if (!plan->proton_script[0]) return 0;

    struct Roots roots;
    roots.n = 0;
    roots_add(&roots, env_lookup(envp, "STEAM_COMPAT_CLIENT_INSTALL_PATH"));
    roots_add_list(&roots, env_lookup(envp, "STEAM_COMPAT_LIBRARY_PATHS"));
    roots_from_path(&roots, env_lookup(envp, "STEAM_COMPAT_INSTALL_PATH"));
    roots_from_path(&roots, env_lookup(envp, "STEAM_COMPAT_DATA_PATH"));
    roots_from_path(&roots, proton_dir);
    const char *home = env_lookup(envp, "HOME");
    if (!home || !*home) home = getenv("HOME");
    if (home && *home) {
        char p[PATH_MAX];
        snprintf(p, sizeof(p), "%s/.local/share/Steam", home);
        roots_add(&roots, p);
        snprintf(p, sizeof(p), "%s/.steam/steam", home);
        roots_add(&roots, p);
    }

    struct Runtime best;
    memset(&best, 0, sizeof(best));
    best.rank = -1;
    best.score = -1;
    const char *forced_runtime = env_lookup(envp, "SABYOS_DEX_RUNTIME");
    if (forced_runtime && *forced_runtime) {
        if (is_exec_file(forced_runtime) && has_suffix(forced_runtime, "_v2-entry-point")) {
            snprintf(best.entry, sizeof(best.entry), "%s", forced_runtime);
            char d[PATH_MAX];
            snprintf(d, sizeof(d), "%s", forced_runtime);
            char *slash = strrchr(d, '/');
            if (slash) *slash = '\0';
            snprintf(best.dir, sizeof(best.dir), "%s", d);
            snprintf(best.name, sizeof(best.name), "forced runtime");
            best.rank = 3;
            best.score = 99;
        } else if (is_dir(forced_runtime)) {
            runtime_add(&best, forced_runtime, major);
            if (best.entry[0]) best.score = 99;
        }
    }
    const char *tool_paths = env_lookup(envp, "STEAM_COMPAT_TOOL_PATHS");
    if (tool_paths) {
        const char *start = tool_paths;
        while (1) {
            const char *sep = strchr(start, ':');
            size_t n = sep ? (size_t)(sep - start) : strlen(start);
            if (n > 0 && n < PATH_MAX) {
                char part[PATH_MAX];
                memcpy(part, start, n);
                part[n] = '\0';
                char entry[PATH_MAX];
                snprintf(entry, sizeof(entry), "%s/_v2-entry-point", part);
                if (is_exec_file(entry)) runtime_add(&best, part, major);
            }
            if (!sep) break;
            start = sep + 1;
        }
    }
    for (int i = 0; i < roots.n; ++i) {
        char common[PATH_MAX];
        snprintf(common, sizeof(common), "%s/steamapps/common", roots.v[i]);
        scan_runtime_dir(&best, common, major);
    }
    {
        char common[PATH_MAX];
        snprintf(common, sizeof(common), "%s", proton_dir);
        char *slash = strrchr(common, '/');
        if (slash) {
            *slash = '\0';
            scan_runtime_dir(&best, common, major);
        }
    }
    if (best.entry[0] == '\0') {
        roots_cleanup(&roots);
        return 0;
    }
    snprintf(plan->entry, sizeof(plan->entry), "%s", best.entry);
    snprintf(plan->runtime_dir, sizeof(plan->runtime_dir), "%s", best.dir);
    snprintf(plan->runtime_name, sizeof(plan->runtime_name), "%s", best.name);

    const char *appid = env_lookup(envp, "STEAM_COMPAT_APP_ID");
    if (!appid || !*appid) appid = env_lookup(envp, "SteamAppId");
    if (!appid || !*appid) appid = "2780980";

    // New argv: runtime entry, --verb=waitforexitandrun, --, proton, runinprefix, rest...
    int argc = 0;
    while (argv[argc]) ++argc;
    plan->argv = (char **)calloc((size_t)argc + 6, sizeof(char *));
    if (!plan->argv) {
        roots_cleanup(&roots);
        return 0;
    }
    int na = 0;
    plan->argv[na++] = plan->entry;
    plan->argv[na++] = (char *)"--verb=waitforexitandrun";
    plan->argv[na++] = (char *)"--";
    plan->argv[na++] = plan->proton_script;
    plan->argv[na++] = (char *)"runinprefix";
    for (int i = 1; i < argc; ++i) plan->argv[na++] = argv[i];
    plan->argv[na] = NULL;

    // New environment: the user's session environment plus the game's Steam
    // compatibility variables, without LD_PRELOAD/LD_AUDIT.
    for (int i = 0; environ && environ[i]; ++i) {
        const char *e = environ[i];
        if (strncmp(e, "LD_PRELOAD=", 11) == 0 || strncmp(e, "LD_AUDIT=", 9) == 0 ||
            strncmp(e, "WINESERVERSOCKET=", 17) == 0 ||
            strncmp(e, "STEAM_COMPAT_", 13) == 0 || strncmp(e, "SteamAppId=", 11) == 0 ||
            strncmp(e, "SteamGameId=", 12) == 0 || strncmp(e, "SteamClientLaunch=", 18) == 0 ||
            strncmp(e, "WINEPREFIX=", 11) == 0 || strncmp(e, "WINEDEBUG=", 10) == 0 ||
            strncmp(e, "PROTON_LOG=", 11) == 0 ||
            strncmp(e, "PRESSURE_VESSEL_", 16) == 0)
            continue;
        sl_push(&plan->env, e);
    }
    static const char *copy_keys[] = {
        "STEAM_COMPAT_CLIENT_INSTALL_PATH", "STEAM_COMPAT_DATA_PATH",
        "STEAM_COMPAT_INSTALL_PATH", "STEAM_COMPAT_SHADER_PATH",
        "STEAM_COMPAT_MOUNTS", "STEAM_COMPAT_LIBRARY_PATHS",
        "STEAM_COMPAT_CONFIG", "SteamAppId", "SteamGameId", "SteamClientLaunch",
        "WINEPREFIX", "WINEDLLOVERRIDES"};
    for (size_t i = 0; i < sizeof(copy_keys) / sizeof(copy_keys[0]); ++i) {
        const char *v = env_lookup(envp, copy_keys[i]);
        if (v && *v) sl_push_kv(&plan->env, copy_keys[i], v);
    }
    char tmp[PATH_MAX * 2];
    if (!env_lookup(plan->env.v, "STEAM_COMPAT_CLIENT_INSTALL_PATH") && roots.n > 0) {
        const char *root = roots.v[0];
        for (int i = 0; i < roots.n; ++i) {
            size_t rl = strlen(roots.v[i]);
            if (strncmp(best.dir, roots.v[i], rl) == 0 && best.dir[rl] == '/') {
                root = roots.v[i];
                break;
            }
        }
        sl_set(&plan->env, "STEAM_COMPAT_CLIENT_INSTALL_PATH", root);
    }
    const char *root = env_lookup(plan->env.v, "STEAM_COMPAT_CLIENT_INSTALL_PATH");
    if (!env_lookup(plan->env.v, "STEAM_COMPAT_DATA_PATH") && root && *root) {
        snprintf(tmp, sizeof(tmp), "%s/steamapps/compatdata/%s", root, appid);
        sl_set(&plan->env, "STEAM_COMPAT_DATA_PATH", tmp);
    }
    if (!env_lookup(plan->env.v, "STEAM_COMPAT_SHADER_PATH") && root && *root) {
        snprintf(tmp, sizeof(tmp), "%s/steamapps/shadercache/%s", root, appid);
        sl_set(&plan->env, "STEAM_COMPAT_SHADER_PATH", tmp);
    }
    if (!env_lookup(plan->env.v, "STEAM_COMPAT_LIBRARY_PATHS")) {
        tmp[0] = '\0';
        for (int i = 0; i < roots.n; ++i) {
            if (i) strncat(tmp, ":", sizeof(tmp) - strlen(tmp) - 1);
            strncat(tmp, roots.v[i], sizeof(tmp) - strlen(tmp) - 1);
            strncat(tmp, "/steamapps", sizeof(tmp) - strlen(tmp) - 1);
        }
        if (tmp[0]) sl_set(&plan->env, "STEAM_COMPAT_LIBRARY_PATHS", tmp);
    }
    if (!env_lookup(plan->env.v, "SteamAppId")) sl_set(&plan->env, "SteamAppId", appid);
    if (!env_lookup(plan->env.v, "SteamGameId")) sl_set(&plan->env, "SteamGameId", appid);
    if (!env_lookup(plan->env.v, "SteamClientLaunch")) sl_set(&plan->env, "SteamClientLaunch", "1");
    sl_set(&plan->env, "STEAM_COMPAT_PROTON", "1");
    sl_set(&plan->env, "STEAM_COMPAT_APP_ID", appid);
    snprintf(tmp, sizeof(tmp), "%s:%s", proton_dir, best.dir);
    sl_set(&plan->env, "STEAM_COMPAT_TOOL_PATHS", tmp);
    if (!env_lookup(plan->env.v, "WINEPREFIX") || !*env_lookup(plan->env.v, "WINEPREFIX")) {
        sl_remove(&plan->env, "WINEPREFIX");
        const char *dp = env_lookup(plan->env.v, "STEAM_COMPAT_DATA_PATH");
        if (dp && *dp) {
            snprintf(tmp, sizeof(tmp), "%s/pfx", dp);
            sl_set(&plan->env, "WINEPREFIX", tmp);
        }
    }
    sl_set(&plan->env, "WINEDEBUG", "-all");
    sl_set(&plan->env, "PROTON_LOG", "0");
    roots_cleanup(&roots);
    return 1;
}

// ---------------------------------------------------------------------------
// Interposed functions
// ---------------------------------------------------------------------------
int execve(const char *path, char *const argv[], char *const envp[]) {
    if (!real_execve) {
        errno = ENOSYS;
        return -1;
    }
    struct Plan plan;
    if (build_plan(path, argv, envp, &plan)) {
        real_execve(plan.entry, plan.argv, plan.env.v);
        int rt_errno = errno;
        plan_free(&plan);
        struct StrList clean;
        build_clean_env(envp, &clean);
        real_execve(path, argv, clean.v);
        int fb_errno = errno;
        sl_free(&clean);
        errno = fb_errno ? fb_errno : rt_errno;
        return -1;
    }
    return real_execve(path, argv, envp);
}

int execv(const char *path, char *const argv[]) {
    if (!real_execv && !real_execve) {
        errno = ENOSYS;
        return -1;
    }
    struct Plan plan;
    if (build_plan(path, argv, environ, &plan)) {
        real_execve(plan.entry, plan.argv, plan.env.v);
        int rt_errno = errno;
        plan_free(&plan);
        struct StrList clean;
        build_clean_env(environ, &clean);
        real_execve(path, argv, clean.v);
        int fb_errno = errno;
        sl_free(&clean);
        errno = fb_errno ? fb_errno : rt_errno;
        return -1;
    }
    if (real_execv) return real_execv(path, argv);
    return real_execve(path, argv, environ);
}

int execvp(const char *file, char *const argv[]) {
    if (!real_execvp && !real_execve) {
        errno = ENOSYS;
        return -1;
    }
    struct Plan plan;
    if (build_plan(file, argv, environ, &plan)) {
        real_execve(plan.entry, plan.argv, plan.env.v);
        int rt_errno = errno;
        plan_free(&plan);
        struct StrList clean;
        build_clean_env(environ, &clean);
        real_execve(file, argv, clean.v);
        int fb_errno = errno;
        sl_free(&clean);
        errno = fb_errno ? fb_errno : rt_errno;
        return -1;
    }
    if (real_execvp) return real_execvp(file, argv);
    return real_execve(file, argv, environ);
}

int execvpe(const char *file, char *const argv[], char *const envp[]) {
    if (!real_execvpe && !real_execve) {
        errno = ENOSYS;
        return -1;
    }
    struct Plan plan;
    if (build_plan(file, argv, envp, &plan)) {
        real_execve(plan.entry, plan.argv, plan.env.v);
        int rt_errno = errno;
        plan_free(&plan);
        struct StrList clean;
        build_clean_env(envp, &clean);
        real_execve(file, argv, clean.v);
        int fb_errno = errno;
        sl_free(&clean);
        errno = fb_errno ? fb_errno : rt_errno;
        return -1;
    }
    if (real_execvpe) return real_execvpe(file, argv, envp);
    return real_execve(file, argv, envp);
}

static int spawn_with_plan(int is_path, pid_t *pid, const char *path,
                           const posix_spawn_file_actions_t *file_actions,
                           const posix_spawnattr_t *attrp, char *const argv[],
                           char *const envp[]) {
    int (*spawn_fn)(pid_t *, const char *, const posix_spawn_file_actions_t *,
                    const posix_spawnattr_t *, char *const[], char *const[]) =
        is_path ? real_posix_spawnp : real_posix_spawn;
    if (!spawn_fn) spawn_fn = real_posix_spawn ? real_posix_spawn : real_posix_spawnp;
    if (!spawn_fn) return ENOSYS;
    struct Plan plan;
    if (build_plan(path, argv, envp, &plan)) {
        int rc = spawn_fn(pid, plan.entry, file_actions, attrp, plan.argv, plan.env.v);
        plan_free(&plan);
        if (rc == 0) return 0;
        struct StrList clean;
        build_clean_env(envp, &clean);
        rc = spawn_fn(pid, path, file_actions, attrp, argv, clean.v);
        sl_free(&clean);
        return rc;
    }
    if (is_path && real_posix_spawnp)
        return real_posix_spawnp(pid, path, file_actions, attrp, argv, envp);
    if (!is_path && real_posix_spawn)
        return real_posix_spawn(pid, path, file_actions, attrp, argv, envp);
    return ENOSYS;
}

int posix_spawn(pid_t *pid, const char *path, const posix_spawn_file_actions_t *file_actions,
                const posix_spawnattr_t *attrp, char *const argv[], char *const envp[]) {
    return spawn_with_plan(0, pid, path, file_actions, attrp, argv, envp);
}

int posix_spawnp(pid_t *pid, const char *file, const posix_spawn_file_actions_t *file_actions,
                 const posix_spawnattr_t *attrp, char *const argv[], char *const envp[]) {
    return spawn_with_plan(1, pid, file, file_actions, attrp, argv, envp);
}
