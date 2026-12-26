// SPDX-License-Identifier: AGPL-3.0-only
//
// RecentsClear — standalone extraction of HyperLight's "最近任务清理按钮" feature.
//
// This Java entry only runs inside com.miui.home (the desktop process in the module's
// scope). It reads the module's shared preferences and mirrors the chosen clear-button
// mode into a tiny config file in the launcher's own data dir. The native library
// (librecentsclear.so, loaded by LSPosed through META-INF/xposed/native_init.list)
// watches that file and patches the in-memory libapp.so accordingly.
package com.kilokoi.recentsclear;

import android.content.SharedPreferences;
import android.os.Process;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;

import io.github.libxposed.api.XposedModule;
import io.github.libxposed.api.XposedModuleInterface.PackageLoadedParam;

public class Main extends XposedModule {

    private static final String TAG = "RecentsClear";
    private static final String SCOPE_PACKAGE = "com.miui.home";
    private static final String PREFS_GROUP = "module";
    private static final String PREF_MODE = "recents_clear_mode";
    private static final String CONFIG_NAME = "recents_clear.cfg";

    /** Kept so the preference change listener is never collected. */
    private SharedPreferences mPrefs;

    @Override
    public void onPackageLoaded(PackageLoadedParam param) {
        if (!SCOPE_PACKAGE.equals(param.getPackageName())) return;
        try {
            SharedPreferences prefs = getRemotePreferences(PREFS_GROUP);
            mPrefs = prefs;
            int mode = prefs.getInt(PREF_MODE, 0);
            writeConfig(mode);
            prefs.registerOnSharedPreferenceChangeListener((shared, key) -> {
                if (key == null || PREF_MODE.equals(key)) {
                    int next = shared.getInt(PREF_MODE, 0);
                    writeConfig(next);
                    log(Log.INFO, TAG, "mode changed -> " + next);
                }
            });
            log(Log.INFO, TAG, "loaded into " + SCOPE_PACKAGE + ", mode=" + mode);
        } catch (Throwable t) {
            log(Log.WARN, TAG, "preferences unavailable: " + t);
        }
    }

    /**
     * Writes the mode ("0" / "1" / "2") into
     * /data/user/&lt;user&gt;/com.miui.home/files/recents_clear.cfg atomically.
     * We are running as com.miui.home here, so its own files dir is writable.
     */
    private void writeConfig(int mode) {
        if (mode < 0 || mode > 2) mode = 0;
        try {
            int user = Process.myUid() / 100000;
            File dir = new File("/data/user/" + user + "/" + SCOPE_PACKAGE + "/files");
            if (!dir.isDirectory() && !dir.mkdirs()) {
                log(Log.WARN, TAG, "cannot create " + dir);
                return;
            }
            File tmp = new File(dir, CONFIG_NAME + ".tmp");
            File dst = new File(dir, CONFIG_NAME);
            try (FileOutputStream out = new FileOutputStream(tmp)) {
                out.write((mode + "\n").getBytes(StandardCharsets.UTF_8));
                out.flush();
                out.getFD().sync();
            }
            if (!tmp.renameTo(dst)) {
                // Extremely unlikely on the same directory; fall back to an in-place write.
                try (FileOutputStream out = new FileOutputStream(dst)) {
                    out.write((mode + "\n").getBytes(StandardCharsets.UTF_8));
                    out.flush();
                }
                //noinspection ResultOfMethodCallIgnored
                tmp.delete();
            }
        } catch (Throwable t) {
            log(Log.WARN, TAG, "writeConfig failed: " + t);
        }
    }
}
