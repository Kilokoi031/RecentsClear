// SPDX-License-Identifier: AGPL-3.0-only
//
// RecentsClear native module.
//
// Runs inside com.miui.home (scope: com.miui.home) and patches the in-memory code of
// MIUI Home's Dart AOT library (libapp.so) so that the "clear button" on the recents
// page follows the user's choice:
//
//   mode 0 (default) : no patch
//   mode 1 (hidden)  : keep the clear action, hide the button
//   mode 2 (off)     : remove both the button and the clear action
//
// The patch semantics are extracted from HyperLight's "最近任务清理按钮" feature
// (rust_clear_button_mode -> feature 18 / feature 9 in its native dashboard patcher).
// See NOTICE for attribution.
//
// The mode is read from a tiny config file the Java entry (running in the same
// com.miui.home process) keeps in sync with the module's shared preferences:
//     /data/user/<user>/com.miui.home/files/recents_clear.cfg   ("0" / "1" / "2")
//
// Target: MIUI Home 8.01.02.9262 and 8.01.03.343 (HyperOS 4, libapp.so arm64).
// Every patch site is verified against its expected original instruction word(s)
// before anything is written; on any mismatch nothing is modified and a warning
// is logged.

#include <android/log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define LOG_TAG "RecentsClear"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

// ---- LSPosed / libxposed native module ABI (API 102) ------------------------------

using Hook = int (*)(void *, void *, void **);
using Unhook = int (*)(void *);
using Loaded = void (*)(const char *, void *);
struct NativeApiEntries {
    uint32_t version;
    Hook hook_func;
    Unhook unhook_func;
};

namespace {

// ---- patch tables -----------------------------------------------------------------

struct Site {
    uint32_t va;          // virtual address inside libapp.so (load bias not included)
    uint32_t old_words[4];
    uint32_t new_words[4];
    int count;            // number of 32-bit words (1 or 4)
    const char *what;
};

// ---- MIUI Home 8.01.02.9262 ---------------------------------------------------------

// mode 1: hidden, clear action kept.
//   _ClearAnimationWidgetState._syncVisibility (0x1160858):
//     +0x14  0x540000a1  b.ne  0x1160880  -> 0x14000005  b   0x1160880  (always run body)
//     +0x30  0x37200142  tbnz  w2,#4,0x11608b0 -> 0x1400000a b 0x11608b0 (always reverse)
//   _ClearAnimationWidgetState.initState (0x13d6948):
//     +0x22c 0x941193a8  bl   0x183ba14 (forward) -> 0x94119145 bl 0x183b088 (reverse)
const Site kHiddenSites_9262[] = {
    {0x116086cu, {0x540000a1u}, {0x14000005u}, 1, "syncVisibility: 同步可见性改为无条件执行"},
    {0x1160888u, {0x37200142u}, {0x1400000au}, 1, "syncVisibility: 可见性切换恒走隐藏分支"},
    {0x13d6b74u, {0x941193a8u}, {0x94119145u}, 1, "initState: 初始动画 forward -> reverse"},
};

// mode 2: off, button and action both removed.
//   RecentsPageState._initHideAndShowRecentsAnimation (0x14035e0):
//     0x1403ac0  0x94000663  bl 0x140544c (_insertClearButtonOverlay) -> nop
//   RecentsPageState._buildFoldDockClearContainer (0x1208234) head:
//     stp x29,x30,[x15,#-0x10]! ; mov x29,x15 ; sub x15,x15,#0x20 ; mov x0,x1
//     -> ldr x0,[x27,#0x6380] ; mov x15,x29 ; ldp x29,x30,[x15],#0x10 ; ret
//        (early-returns the constant empty widget found at the tail of the same function)
const Site kOffSites_9262[] = {
    {0x1403ac0u, {0x94000663u}, {0xd503201fu}, 1, "最近任务：不再插入清理按钮悬浮层"},
    {0x1208234u,
     {0xa9bf79fdu, 0xaa0f03fdu, 0xd10081efu, 0xaa0103e0u},
     {0xf971c360u, 0xaa1d03efu, 0xa8c179fdu, 0xd65f03c0u},
     4, "折叠屏清理容器：函数头早返回常量空 widget"},
};

// ---- MIUI Home 8.01.03.343 ----------------------------------------------------------

// mode 1: hidden, clear action kept.
//   _ClearAnimationWidgetState._syncVisibility (0x14020f4):
//     +0x14  0x1402108  0x540000a1  b.ne  0x140211c -> 0x14000005  b 0x140211c
//     +0x30  0x1402124  0x37200142  tbnz  w2,#4,0x140214c -> 0x1400000a b 0x140214c
//   _ClearAnimationWidgetState.initState (0x164fd5c):
//     +0x22c 0x164ff88  0x940fcb6a  bl 0x1a42d30 (AnimationController.forward)
//                        -> 0x940fcaac bl 0x1a42a38 (AnimationController.reverse)
const Site kHiddenSites_343[] = {
    {0x1402108u, {0x540000a1u}, {0x14000005u}, 1, "syncVisibility: 同步可见性改为无条件执行"},
    {0x1402124u, {0x37200142u}, {0x1400000au}, 1, "syncVisibility: 可见性切换恒走隐藏分支"},
    {0x164ff88u, {0x940fcb6au}, {0x940fcaacu}, 1, "initState: 初始动画 forward -> reverse"},
};

// mode 2: off, button and action both removed.
//   RecentsPageState._initHideAndShowRecentsAnimation (0x167da9c):
//     0x167df74  0x94000663  bl 0x167f900 (_insertClearButtonOverlay) -> nop
//   RecentsPageState._buildFoldDockClearContainer (0x149d0a0) head:
//     stp x29,x30,[x15,#-0x10]! ; mov x29,x15 ; sub x15,x15,#0x20 ; mov x0,x1
//     -> ldr x0,[x27,#0x63e0] ; mov x15,x29 ; ldp x29,x30,[x15],#0x10 ; ret
const Site kOffSites_343[] = {
    {0x167df74u, {0x94000663u}, {0xd503201fu}, 1, "最近任务：不再插入清理按钮悬浮层"},
    {0x149d0a0u,
     {0xa9bf79fdu, 0xaa0f03fdu, 0xd10081efu, 0xaa0103e0u},
     {0xf971f360u, 0xaa1d03efu, 0xa8c179fdu, 0xd65f03c0u},
     4, "折叠屏清理容器：函数头早返回常量空 widget"},
};

struct Profile {
    const char *name;
    const Site *hidden;
    int hidden_count;
    const Site *off;
    int off_count;
};

// The launcher version is identified purely by verifying the expected original words
// at each site: mismatching addresses on another build simply fail the check.
const Profile kProfiles[] = {
    {"8.01.02.9262", kHiddenSites_9262, 3, kOffSites_9262, 2},
    {"8.01.03.343", kHiddenSites_343, 3, kOffSites_343, 2},
};
constexpr int kProfileCount = static_cast<int>(sizeof(kProfiles) / sizeof(kProfiles[0]));

// ---- state ------------------------------------------------------------------------

std::atomic<bool> g_thread_started{false};
std::atomic<uintptr_t> g_libapp_base{0};  // load bias of the target libapp.so
pid_t g_entry_pid = 0;           // pid of the process that called native_init
const Profile *g_profile = nullptr;  // matched launcher build (nullptr = none yet)
int g_applied = -1;              // -1 = never decided, 0 = default, 1 = hidden, 2 = off

constexpr int kModeDefault = 0;
constexpr int kModeHidden = 1;
constexpr int kModeOff = 2;

// ---- process detection ------------------------------------------------------------

bool read_self_cmdline(char *buf, size_t size) {
    int fd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t n = read(fd, buf, size - 1);
    close(fd);
    if (n <= 0) return false;
    buf[n] = '\0';
    return true;
}

bool is_launcher_cmdline() {
    char buf[64] = {0};
    if (!read_self_cmdline(buf, sizeof(buf))) return false;
    return strcmp(buf, "com.miui.home") == 0;
}

bool is_spawner_exe() {
    char path[128] = {0};
    ssize_t n = readlink("/proc/self/exe", path, sizeof(path) - 1);
    return n > 0 && strcmp(path, "/system_ext/bin/hyos_spawner") == 0;
}

// HyperOS 4 starts some processes (including the launcher) through the pre-forked
// hyos_spawner runtime: the forked child still reports /proc/self/exe == hyos_spawner
// until its cmdlne is updated, so a launcher child is recognised by uid >= 10000 or by
// a pid that differs from the pre-fork entry pid. The pre-fork parent (root, pid ==
// entry pid, exe == spawner) is never treated as the launcher.
bool is_launcher_process() {
    if (getuid() >= 10000) return is_launcher_cmdline();
    if (!is_spawner_exe()) return is_launcher_cmdline();
    return getpid() != g_entry_pid && is_launcher_cmdline();
}

// ---- locating libapp.so -----------------------------------------------------------

int find_libapp_cb(struct dl_phdr_info *info, size_t, void *data) {
    const char *name = info->dlpi_name;
    if (name != nullptr) {
        const size_t len = strlen(name);
        static const char kSuffix[] = "libapp.so";
        const size_t suffix_len = sizeof(kSuffix) - 1;
        if (len >= suffix_len && strcmp(name + len - suffix_len, kSuffix) == 0) {
            *reinterpret_cast<uintptr_t *>(data) = static_cast<uintptr_t>(info->dlpi_addr);
            return 1;
        }
    }
    return 0;
}

uintptr_t lookup_libapp_base() {
    uintptr_t base = 0;
    dl_iterate_phdr(find_libapp_cb, &base);
    return base;
}

// ---- config file ------------------------------------------------------------------

// Primary location: written by the Java entry (Main.java) from the module's remote
// preferences into the launcher's own files dir.
void config_path(char *out, size_t size) {
    const unsigned user = static_cast<unsigned>(getuid() / 100000);
    snprintf(out, size, "/data/user/%u/com.miui.home/files/recents_clear.cfg", user);
}

// Fallback location: the settings app also drops the mode into its own external media
// dir (no permission needed to write it there). Used when the Java entry in the
// launcher process has not run yet or is unavailable. Reading another app's media dir
// may be denied on some builds; then this path simply reports "absent".
void external_config_path(char *out, size_t size) {
    const unsigned user = static_cast<unsigned>(getuid() / 100000);
    snprintf(out, size,
             "/storage/emulated/%u/Android/media/com.kilokoi.recentsclear/recents_clear.cfg",
             user);
}

// Returns 0..2, or -1 when the file is absent / not a valid single digit.
int read_mode(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f == nullptr) return -1;
    char buf[8] = {0};
    const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    if (n == 0) return -1;
    if (buf[0] < '0' || buf[0] > '2') return -1;
    if (n > 1 && buf[1] > ' ') return -1;
    return buf[0] - '0';
}

// ---- patching ---------------------------------------------------------------------

uint32_t load_code_word(uint32_t va) {
    return *reinterpret_cast<volatile const uint32_t *>(
        g_libapp_base.load(std::memory_order_relaxed) + va);
}

bool write_code_words(uint32_t va, const uint32_t *words, int count) {
    const uintptr_t addr = g_libapp_base.load(std::memory_order_relaxed) + va;
    const long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0) return false;
    const uintptr_t start = addr & ~(static_cast<uintptr_t>(page_size) - 1);
    const uintptr_t end = (addr + static_cast<uintptr_t>(count) * 4u +
                           static_cast<uintptr_t>(page_size) - 1) &
                          ~(static_cast<uintptr_t>(page_size) - 1);
    if (mprotect(reinterpret_cast<void *>(start), end - start,
                 PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        LOGW("mprotect(rwx) %#lx len %#lx failed: %s", static_cast<unsigned long>(addr),
             static_cast<unsigned long>(end - start), strerror(errno));
        return false;
    }
    memcpy(reinterpret_cast<void *>(addr), words, static_cast<size_t>(count) * 4u);
    __builtin___clear_cache(reinterpret_cast<char *>(addr),
                            reinterpret_cast<char *>(addr) + count * 4);
    mprotect(reinterpret_cast<void *>(start), end - start, PROT_READ | PROT_EXEC);
    return true;
}

bool site_all_old(const Site &s) {
    for (int i = 0; i < s.count; i++) {
        if (load_code_word(s.va + static_cast<uint32_t>(i) * 4u) != s.old_words[i]) return false;
    }
    return true;
}

bool site_all_new(const Site &s) {
    for (int i = 0; i < s.count; i++) {
        if (load_code_word(s.va + static_cast<uint32_t>(i) * 4u) != s.new_words[i]) return false;
    }
    return true;
}

// Writes the site's new (patched = true) or old words; requires the site to be fully in
// the opposite state first, so a half-modified or foreign function is never touched.
bool site_set(const Site &s, bool patched) {
    if (patched) {
        if (site_all_new(s)) return true;
        if (!site_all_old(s)) {
            LOGW("site %#x 内容与预期不符，跳过 (%s)", s.va, s.what);
            return false;
        }
        if (!write_code_words(s.va, s.new_words, s.count)) return false;
        LOGI("patched %#x (%d words) %s", s.va, s.count, s.what);
        return true;
    }
    if (site_all_old(s)) return true;
    if (!site_all_new(s)) {
        LOGW("restore site %#x 内容与预期不符，跳过 (%s)", s.va, s.what);
        return false;
    }
    if (!write_code_words(s.va, s.old_words, s.count)) return false;
    LOGI("restored %#x (%d words) %s", s.va, s.count, s.what);
    return true;
}

struct SiteTable {
    const Site *sites;
    int count;
};

SiteTable sites_for_mode(const Profile &p, int mode) {
    if (mode == kModeHidden) return {p.hidden, p.hidden_count};
    if (mode == kModeOff) return {p.off, p.off_count};
    return {nullptr, 0};
}

bool table_all_old(const SiteTable &t) {
    for (int i = 0; i < t.count; i++) {
        if (!site_all_old(t.sites[i])) return false;
    }
    return true;
}

// Identify the launcher build by checking that every site of `mode` still holds its
// expected original words. Mismatching addresses on another build simply fail.
const Profile *find_profile(int mode) {
    for (int i = 0; i < kProfileCount; i++) {
        if (table_all_old(sites_for_mode(kProfiles[i], mode))) return &kProfiles[i];
    }
    return nullptr;
}

void switch_mode(int new_mode) {
    const int old = g_applied;
    if (old == new_mode) return;
    if (g_profile != nullptr && (old == kModeHidden || old == kModeOff)) {
        const SiteTable prev = sites_for_mode(*g_profile, old);
        for (int i = 0; i < prev.count; i++) site_set(prev.sites[i], false);
    }
    if (new_mode == kModeHidden || new_mode == kModeOff) {
        const Profile *p = find_profile(new_mode);
        if (p == nullptr) {
            // Launcher version mismatch: leave everything untouched.
            LOGW("libapp.so 与已知版本（8.01.02.9262 / 8.01.03.343）不一致，未修改任何内容");
            g_profile = nullptr;
            g_applied = kModeDefault;
            return;
        }
        g_profile = p;
        const SiteTable next = sites_for_mode(*p, new_mode);
        bool ok = true;
        for (int i = 0; i < next.count; i++) {
            if (!site_set(next.sites[i], true)) ok = false;
        }
        if (ok) LOGI("libapp.so 版本 %s", p->name);
        g_applied = ok ? new_mode : kModeDefault;
    } else {
        g_profile = nullptr;
        g_applied = kModeDefault;
    }
    LOGI("mode -> %d (applied=%d)", new_mode, g_applied);
}

// If something rewrote our patched code back to the original, put the patch back.
void ensure_mode(int mode) {
    if (g_profile == nullptr) return;
    const SiteTable t = sites_for_mode(*g_profile, mode);
    for (int i = 0; i < t.count; i++) {
        const Site &s = t.sites[i];
        if (site_all_new(s)) continue;
        if (site_all_old(s)) {
            LOGW("patch %#x 被还原，重新应用", s.va);
            site_set(s, true);
        }
    }
}

// ---- watcher thread ---------------------------------------------------------------

void *watcher_main(void *) {
    char path[200];
    char fallback[200];
    config_path(path, sizeof(path));
    external_config_path(fallback, sizeof(fallback));
    LOGI("watcher started, cfg=%s (fallback %s)", path, fallback);

    int last_requested = -1;

    for (;;) {
        if (g_libapp_base.load(std::memory_order_relaxed) == 0) {
            const uintptr_t base = lookup_libapp_base();
            if (base != 0) {
                g_libapp_base.store(base, std::memory_order_relaxed);
                LOGI("libapp.so base=%#lx", static_cast<unsigned long>(base));
            } else {
                usleep(100 * 1000);
                continue;
            }
        }

        int mode = read_mode(path);
        if (mode < 0) mode = read_mode(fallback);
        if (mode >= 0) {
            if (mode != last_requested) {
                last_requested = mode;
                switch_mode(mode);
            } else if (mode != kModeDefault && g_applied == mode) {
                ensure_mode(mode);
            }
        }
        usleep(250 * 1000);
    }
    return nullptr;
}

void start_watcher_once() {
    bool expected = false;
    if (!g_thread_started.compare_exchange_strong(expected, true)) return;
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    const int rc = pthread_create(&thread, &attr, watcher_main, nullptr);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        LOGW("pthread_create failed: %d", rc);
        g_thread_started.store(false);
    }
}

// Called from every place that might indicate "we are now the launcher".
void maybe_start() {
    if (g_thread_started.load()) return;
    if (!is_launcher_process()) return;
    start_watcher_once();
}

// ---- LSPosed hooks (only used to survive the hyos_spawner pre-fork runtime) --------

void (*original_setprogname)(const char *) = nullptr;
int (*original_property_get)(const char *, char *) = nullptr;

void hooked_setprogname(const char *name) {
    if (original_setprogname != nullptr) original_setprogname(name);
    if (name != nullptr && strcmp(name, "com.miui.home") == 0) maybe_start();
}

int hooked_property_get(const char *name, char *value) {
    maybe_start();
    return original_property_get != nullptr ? original_property_get(name, value) : 0;
}

void on_library_loaded(const char *name, void *) {
    if (name != nullptr) {
        const size_t len = strlen(name);
        static const char kSuffix[] = "libapp.so";
        const size_t suffix_len = sizeof(kSuffix) - 1;
        if (len >= suffix_len && strcmp(name + len - suffix_len, kSuffix) == 0) {
            if (g_libapp_base.load(std::memory_order_relaxed) == 0) {
                g_libapp_base.store(lookup_libapp_base(), std::memory_order_relaxed);
            }
        }
    }
    maybe_start();
}

}  // namespace

extern "C" [[gnu::visibility("default")]] [[gnu::used]]
Loaded native_init(const NativeApiEntries *api) {
    if (api == nullptr || api->hook_func == nullptr) return nullptr;
    g_entry_pid = getpid();
    LOGI("native_init pid=%d uid=%d spawner=%d", static_cast<int>(g_entry_pid),
         static_cast<int>(getuid()), is_spawner_exe() ? 1 : 0);

    // Under HyperOS's pre-forked hyos_spawner the library is initialized before fork;
    // follow the process name until this process becomes the launcher. In a direct
    // launcher start there is nothing to hook.
    if (is_spawner_exe()) {
        void *target = dlsym(RTLD_DEFAULT, "__system_property_get");
        if (target != nullptr) {
            api->hook_func(target, reinterpret_cast<void *>(hooked_property_get),
                           reinterpret_cast<void **>(&original_property_get));
        }
        target = dlsym(RTLD_DEFAULT, "setprogname");
        if (target != nullptr) {
            api->hook_func(target, reinterpret_cast<void *>(hooked_setprogname),
                           reinterpret_cast<void **>(&original_setprogname));
        }
    }

    // Direct launcher start (or the launcher library was already loaded).
    if (is_launcher_process()) {
        if (g_libapp_base.load(std::memory_order_relaxed) == 0) {
            g_libapp_base.store(lookup_libapp_base(), std::memory_order_relaxed);
        }
        maybe_start();
    }
    return on_library_loaded;
}
