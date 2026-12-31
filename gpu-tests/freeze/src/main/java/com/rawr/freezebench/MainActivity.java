package com.rawr.freezebench;

import android.app.Activity;
import android.content.ContentValues;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.provider.MediaStore;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.time.LocalDateTime;
import java.time.format.DateTimeFormatter;

/** Two buttons and a log. The report is saved to Downloads after each run. */
public final class MainActivity extends Activity {
    // Survives activity recreation, so a second run cannot start by accident.
    private static boolean busy;
    private TextView text;
    private ScrollView scroll;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setFitsSystemWindows(true);
        column.addView(button("Quick run (a few minutes)", () -> start(false)));
        column.addView(button("Full run (longer, 12 to 30 frames at full size)", () -> start(true)));
        column.addView(button("Cancel", Bench::cancel));
        text = new TextView(this);
        text.setTypeface(android.graphics.Typeface.MONOSPACE);
        text.setTextSize(11);
        text.setTextIsSelectable(true);
        text.setText("Synthetic frames only. Keep this screen open while a run is active.\n"
            + "Let the phone cool down and unplug it before a run.\n");
        scroll = new ScrollView(this);
        scroll.addView(text);
        column.addView(scroll);
        setContentView(column);
    }

    private Button button(String label, Runnable action) {
        Button button = new Button(this);
        button.setText(label);
        button.setAllCaps(false);
        button.setOnClickListener(v -> action.run());
        return button;
    }

    private void add(String line) {
        runOnUiThread(() -> {
            text.append(line + "\n");
            scroll.post(() -> scroll.fullScroll(ScrollView.FOCUS_DOWN));
        });
    }

    private void start(boolean full) {
        if (busy) {
            add("A run is already active.");
            return;
        }
        busy = true;
        text.setText("");
        new Thread(() -> {
            try {
                String report = Bench.report(getApplicationContext(), full, 3, this::add);
                add("Saved to " + save(report, full));
                add(report.substring(0, Math.max(0, report.indexOf("--- records ---"))));
            } catch (Throwable error) {
                add("Run failed: " + error);
            } finally {
                runOnUiThread(() -> busy = false);
            }
        }, "freeze-bench").start();
    }

    private String save(String report, boolean full) throws Exception {
        String name = "freeze-bench-" + (full ? "full-" : "quick-")
            + LocalDateTime.now().format(DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss")) + ".txt";
        ContentValues values = new ContentValues();
        values.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
        values.put(MediaStore.MediaColumns.MIME_TYPE, "text/plain");
        values.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS);
        Uri uri = getContentResolver().insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values);
        if (uri == null) throw new IllegalStateException("cannot create the Downloads file");
        try (OutputStream out = getContentResolver().openOutputStream(uri)) {
            out.write(report.getBytes(StandardCharsets.UTF_8));
        }
        return "Downloads/" + name;
    }
}
