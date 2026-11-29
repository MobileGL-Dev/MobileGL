package top.mobilegl.plugin;

import android.app.Service;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Message;
import android.os.Messenger;
import android.os.Process;
import android.os.RemoteException;
import android.system.Os;
import android.view.Surface;

import java.util.concurrent.atomic.AtomicBoolean;

import org.json.JSONObject;

public final class TestService extends Service {
    static final int RUN = 1;
    static final int RESULT = 2;
    static final int CANCEL = 3;
    static final String SAMPLE = "sample";
    static final String ENVIRONMENT = "environment";
    static final String TRACE_URI = "traceUri";
    static final String REPORT = "report";
    static final String SURFACE = "surface";
    static final String VSYNC = "vsync";
    private static final long TIMEOUT_MS = 90_000;
    private static final long CANCEL_TIMEOUT_MS = 6_000;
    static final String BACKEND_ENV_PRIORITY = "MOBILEGL_TEST_BACKEND_ENV_PRIORITY";

    private static native String nativeRunSample(String sample, Surface surface, boolean vsync, AtomicBoolean canceled);

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Messenger requests = new Messenger(new Handler(Looper.getMainLooper(), this::onRequest));
    private final AtomicBoolean canceled = new AtomicBoolean();
    private boolean started;
    private boolean finished;
    private boolean runningTrace;

    @Override
    public IBinder onBind(Intent intent) {
        return requests.getBinder();
    }

    @Override
    public boolean onUnbind(Intent intent) {
        if (started) exit();
        return false;
    }

    private boolean onRequest(Message message) {
        if (message.what == CANCEL) {
            if (runningTrace) {
                exit();
            } else if (started && !finished && canceled.compareAndSet(false, true)) {
                main.postDelayed(this::exit, CANCEL_TIMEOUT_MS);
            }
            return true;
        }
        if (message.what != RUN || started || message.replyTo == null) return false;
        started = true;
        Messenger reply = message.replyTo;
        Bundle args = message.getData();
        Uri trace = args.getParcelable(TRACE_URI);
        runningTrace = trace != null;
        if (!runningTrace) main.postDelayed(() -> finish(reply, error("Timed out")), TIMEOUT_MS);
        new Thread(() -> {
            String result;
            Surface surface = args.getParcelable(SURFACE);
            try {
                result = trace == null ? runSample(args, surface)
                        : TraceTest.run(this, trace, args.getBundle(ENVIRONMENT));
            } catch (Exception | LinkageError failure) {
                String detail = failure.getMessage();
                result = error(detail == null ? failure.getClass().getSimpleName() : detail);
            } finally {
                if (surface != null) surface.release();
            }
            String report = result == null ? error("No result") : result;
            main.post(() -> finish(reply, report));
        }, "MobileGLTest").start();
        return true;
    }

    private String runSample(Bundle args, Surface surface) throws Exception {
        String sample = args.getString(SAMPLE);
        if (sample == null || sample.isEmpty()) throw new IllegalArgumentException("Select a sample");
        Bundle overrides = args.getBundle(ENVIRONMENT);
        if (overrides != null) {
            for (String name : overrides.keySet()) {
                String value = overrides.getString(name);
                if (value == null) Os.unsetenv(name);
                else Os.setenv(name, value, true);
            }
            if (overrides.containsKey(ServerEnvironment.BACKEND)) {
                // A Test selection also applies to a renderer process it spawns.
                Os.setenv(BACKEND_ENV_PRIORITY, "1", true);
            }
        }
        System.loadLibrary("MobileGL");
        if (surface == null || !surface.isValid()) throw new IllegalStateException("Surface unavailable");
        return nativeRunSample(sample, surface, args.getBoolean(VSYNC, true), canceled);
    }

    private static String error(String detail) {
        return "{\"error\":" + JSONObject.quote(detail) + "}";
    }

    private void finish(Messenger reply, String report) {
        if (finished) return;
        finished = true;
        main.removeCallbacksAndMessages(null);
        Message result = Message.obtain(null, RESULT);
        result.getData().putString(REPORT, report);
        try {
            reply.send(result);
        } catch (RemoteException ignored) {
            exit();
            return;
        }
        // The client unbinds after reading the report. Exit even if it stops responding.
        main.postDelayed(this::exit, 1_000);
    }

    private void exit() {
        TraceTest.discardInput(this);
        Process.killProcess(Process.myPid());
    }
}
