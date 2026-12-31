package com.rawr.freezebench;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.Build;
import android.os.PowerManager;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** Runs the native benchmark and assembles one report. No camera, no photos. */
public final class Bench {
    static { System.loadLibrary("rawr_freeze_bench"); }

    public interface Progress { void say(String line); }

    private interface Listener extends Progress { int thermal(); }

    private static native String run(boolean full, int samples, String logPath, Listener listener);
    public static native void cancel();

    private static String device(Context context) {
        Intent battery = context.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        int tenths = battery == null ? 0 : battery.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0);
        int level = battery == null ? -1 : battery.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
        int plugged = battery == null ? -1 : battery.getIntExtra(BatteryManager.EXTRA_PLUGGED, -1);
        return Build.MANUFACTURER + " " + Build.MODEL + ", SoC " + Build.SOC_MANUFACTURER + " " + Build.SOC_MODEL
            + ", Android " + Build.VERSION.RELEASE + ", battery " + level + "% " + tenths / 10.0 + "C plugged=" + plugged
            + ", thermal status " + context.getSystemService(PowerManager.class).getCurrentThermalStatus();
    }

    /** Blocks. Returns the whole report: device, summary table and raw records. */
    public static String report(Context context, boolean full, int samples, Progress progress) throws IOException {
        File dir = new File(context.getFilesDir(), "freeze-results");
        if (!dir.exists() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        String name = full ? "full" : "quick";
        File log = new File(dir, name + ".jsonl");
        PowerManager power = context.getSystemService(PowerManager.class);
        String before = device(context);
        progress.say(before);
        String summary = run(full, samples, log.getAbsolutePath(), new Listener() {
            @Override public void say(String line) { progress.say(line); }
            @Override public int thermal() { return power.getCurrentThermalStatus(); }
        });
        String report = "RAWR Frame Freeze benchmark, Stage 20, preset " + name + "\nbefore: " + before
            + "\nafter:  " + device(context) + "\n\n" + summary + "\n--- records ---\n"
            + new String(Files.readAllBytes(log.toPath()), StandardCharsets.UTF_8);
        Files.write(new File(dir, name + ".txt").toPath(), report.getBytes(StandardCharsets.UTF_8));
        return report;
    }
}
