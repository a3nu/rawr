package com.rawr.freezebench;

import static org.junit.Assert.assertTrue;

import android.os.Bundle;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;
import org.junit.Test;
import org.junit.runner.RunWith;

/** Scripted form of the two buttons. Pass -e preset full and -e samples N. */
@RunWith(AndroidJUnit4.class)
public class FreezeBenchTest {
    @Test public void freezeKernel() throws Exception {
        Bundle arguments = InstrumentationRegistry.getArguments();
        boolean full = "full".equals(arguments.getString("preset"));
        int samples = Integer.parseInt(arguments.getString("samples", "3"));
        String report = Bench.report(InstrumentationRegistry.getInstrumentation().getTargetContext(), full, samples,
            line -> android.util.Log.i("RawrFreeze", line));
        assertTrue("See files/freeze-results", report.contains("RESULT: all correctness checks passed"));
    }
}
