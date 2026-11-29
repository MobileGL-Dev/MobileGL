package top.mobilegl.plugin;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Message;
import android.os.Messenger;
import android.os.RemoteException;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.Locale;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

public final class TestActivity extends Activity {
    private static final int PICK_TRACE = 1;
    private static native String nativeSampleCatalog();

    private final Handler main = new Handler(Looper.getMainLooper());
    private final ArrayList<String> samples = new ArrayList<>();
    private Spinner sample;
    private Button environment;
    private EnvironmentOptions environmentOptions;
    private Button run;
    private Button replayTrace;
    private Switch vsync;
    private FrameLayout previewFrame;
    private SurfaceView preview;
    private boolean previewReady;
    private ImageView snapshot;
    private String snapshotPath;
    private static final int FRAME_WIDTH = 1280;
    private static final int FRAME_HEIGHT = 720;
    private TextView report;
    private String result;
    private Run active;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xFF121212);
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        int padding = dp(16);
        content.setPadding(padding, padding, padding, padding);
        scroll.addView(content);
        setContentView(NavBar.wrap(this, scroll, NavBar.TAB_TEST));

        TextView title = text("MobileGL Test", 20);
        title.setTypeface(null, Typeface.BOLD);
        content.addView(title);
        content.addView(text("Scene", 14));
        sample = new Spinner(this);
        sample.setContentDescription("Scene");
        content.addView(sample);

        environment = new Button(this);
        environmentOptions = new EnvironmentOptions(this, this::updateEnvironmentLabel);
        environment.setOnClickListener(view -> environmentOptions.show());
        if (state != null) environmentOptions.restore(state.getBundle("environmentOptions"));
        updateEnvironmentLabel();
        content.addView(environment);

        vsync = new Switch(this);
        vsync.setText("VSync");
        vsync.setChecked(state == null || state.getBoolean("vsync", true));
        content.addView(vsync);

        run = new Button(this);
        run.setText("Run");
        run.setOnClickListener(view -> {
            if (active == null) startRun();
            else active.cancel();
        });
        content.addView(run);
        replayTrace = new Button(this);
        replayTrace.setText("Replay trace…");
        replayTrace.setOnClickListener(view -> {
            if (active == null) chooseTrace();
            else if (active.isTrace()) active.cancel();
        });
        content.addView(replayTrace);
        previewFrame = new FrameLayout(this);
        content.addView(previewFrame);
        replacePreview();
        snapshot = new ImageView(this);
        snapshot.setScaleType(ImageView.ScaleType.FIT_CENTER);
        snapshot.setBackgroundColor(0xFF121212);
        snapshot.setContentDescription("Trace snapshot");
        previewFrame.addView(snapshot, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        showSnapshot(state == null ? null : state.getString("snapshotPath"));
;
        report = text("", 14);
        report.setTextIsSelectable(true);
        content.addView(report);

        try {
            System.loadLibrary("MobileGL");
            JSONArray catalog = new JSONArray(nativeSampleCatalog());
            for (int i = 0; i < catalog.length(); i++) samples.add(catalog.getString(i));
            ArrayAdapter<String> adapter = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, samples);
            adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
            sample.setAdapter(adapter);
            if (state != null) {
                sample.setSelection(Math.max(0, samples.indexOf(state.getString("sample"))));
                result = state.getString("result");
                report.setText(result);
            }
        } catch (LinkageError | JSONException failure) {
            showResult("Samples unavailable: " + failure.getMessage());
        }
        run.setEnabled(canRunScene());
    }

    private void replacePreview() {
        SurfaceView previous = preview;
        previewReady = false;
        preview = new SurfaceView(this) {
            @Override
            protected void onMeasure(int widthSpec, int heightSpec) {
                int width = MeasureSpec.getSize(widthSpec);
                setMeasuredDimension(width, width * FRAME_HEIGHT / FRAME_WIDTH);
            }
        };
        preview.setContentDescription("Live sample surface");
        preview.getHolder().setFixedSize(FRAME_WIDTH, FRAME_HEIGHT);
        preview.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder holder) {}
            @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                if (holder != preview.getHolder()) return;
                previewReady = holder.getSurface().isValid();
                if (active == null) run.setEnabled(canRunScene());
            }
            @Override public void surfaceDestroyed(SurfaceHolder holder) {
                if (holder != preview.getHolder()) return;
                previewReady = false;
                if (active == null) run.setEnabled(false);
                else if (!active.isTrace() && !active.received) active.cancel();
            }
        });
        if (previous != null) previewFrame.removeView(previous);
        previewFrame.addView(preview, 0, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.WRAP_CONTENT));
    }

    private boolean canRunScene() {
        return previewReady && !samples.isEmpty();
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putString("sample", (String) sample.getSelectedItem());
        state.putBundle("environmentOptions", environmentOptions.snapshot());
        state.putString("result", result);
        state.putString("snapshotPath", snapshotPath);
        state.putBoolean("vsync", vsync.isChecked());
    }

    @Override
    protected void onDestroy() {
        if (active != null) active.complete();
        super.onDestroy();
    }

    private void chooseTrace() {
        Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        try {
            startActivityForResult(picker, PICK_TRACE);
        } catch (ActivityNotFoundException error) {
            showResult("No file picker is available");
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != PICK_TRACE || resultCode != RESULT_OK || active != null) return;
        Uri trace = data == null ? null : data.getData();
        if (trace == null) {
            showResult("No trace file was selected");
            return;
        }
        start(new Run("Trace replay", trace, environmentOptions.snapshot(), false));
    }

    private void startRun() {
        Surface surface = preview.getHolder().getSurface();
        if (!previewReady || !surface.isValid()) {
            showResult("Surface unavailable");
            return;
        }
        start(new Run((String) sample.getSelectedItem(), null, environmentOptions.snapshot(), vsync.isChecked()));
    }

    private void start(Run request) {
        showSnapshot(null);
        active = request;
        if (active.bind()) {
            setRunning(true);
            showResult(request.isTrace() ? "Importing and replaying trace…" : "Running…");
        } else {
            active = null;
            showResult("Test process unavailable");
        }
    }

    private void updateEnvironmentLabel() {
        int count = environmentOptions.snapshot().size();
        environment.setText(count == 0 ? "Environment" : "Environment (" + count + ")");
    }

    private void setRunning(boolean running) {
        sample.setEnabled(!running);
        environment.setEnabled(!running);
        vsync.setEnabled(!running);
        boolean replaying = running && active.isTrace();
        run.setText(running && !replaying ? "Cancel" : "Run");
        run.setEnabled(!replaying && (running || canRunScene()));
        replayTrace.setText(replaying ? "Cancel trace replay" : "Replay trace…");
        replayTrace.setEnabled(!running || replaying);
    }

    private final class Run implements ServiceConnection {
        private final String name;
        private final Uri trace;
        private final Bundle overrides;
        private final boolean useVsync;
        private Messenger worker;
        private boolean bound;
        private boolean cancelled;
        private boolean received;
        private final Runnable unavailable = () -> fail("Test process unavailable");

        Run(String name, Uri trace, Bundle overrides, boolean useVsync) {
            this.name = name;
            this.trace = trace;
            this.overrides = overrides;
            this.useVsync = useVsync;
        }

        boolean isTrace() {
            return trace != null;
        }

        private Button cancelButton() {
            return isTrace() ? replayTrace : run;
        }

        boolean bind() {
            bound = bindService(new Intent(TestActivity.this, TestService.class), this, Context.BIND_AUTO_CREATE);
            if (bound) main.postDelayed(unavailable, 10_000);
            return bound;
        }

        @Override
        public void onServiceConnected(ComponentName component, IBinder binder) {
            if (active != this || worker != null) return;
            main.removeCallbacks(unavailable);
            worker = new Messenger(binder);
            Message request = Message.obtain(null, TestService.RUN);
            request.getData().putBundle(TestService.ENVIRONMENT, overrides);
            if (isTrace()) {
                request.getData().putParcelable(TestService.TRACE_URI, trace);
            } else {
                Surface surface = preview.getHolder().getSurface();
                if (!surface.isValid()) {
                    fail("Surface unavailable");
                    return;
                }
                request.getData().putString(TestService.SAMPLE, name);
                request.getData().putBoolean(TestService.VSYNC, useVsync);
                request.getData().putParcelable(TestService.SURFACE, surface);
            }
            request.replyTo = new Messenger(new Handler(Looper.getMainLooper(), this::onResult));
            try {
                worker.send(request);
            } catch (RemoteException error) {
                fail("Test process unavailable");
            }
        }

        private boolean onResult(Message message) {
            if (message.what != TestService.RESULT || active != this) return false;
            received = true;
            if (cancelled) return true;
            String json = message.getData().getString(TestService.REPORT, "");
            if (isTrace()) showTraceReport(json);
            else showResult(formatReport(name, json));
            cancelButton().setEnabled(false);
            return true;
        }

        @Override
        public void onServiceDisconnected(ComponentName component) {
            if (active != this) return;
            if (!received) {
                if (!cancelled) showResult(name + "\nTest process exited");
                // An interrupted EGL producer may still own the old buffer queue.
                if (!isTrace()) replacePreview();
            }
            complete();
        }

        @Override
        public void onBindingDied(ComponentName component) {
            onServiceDisconnected(component);
        }

        @Override
        public void onNullBinding(ComponentName component) {
            fail("Test process unavailable");
        }

        void cancel() {
            if (cancelled) return;
            cancelled = true;
            showResult("Canceled");
            if (worker == null) {
                complete();
                return;
            }
            cancelButton().setEnabled(false);
            try {
                worker.send(Message.obtain(null, TestService.CANCEL));
            } catch (RemoteException ignored) {
                onServiceDisconnected(null);
            }
        }

        private void fail(String detail) {
            if (active != this) return;
            showResult(detail);
            complete();
        }

        void complete() {
            main.removeCallbacks(unavailable);
            if (bound) unbindService(this);
            bound = false;
            if (active != this) return;
            active = null;
            setRunning(false);
        }
    }

    private static String formatReport(String name, String json) {
        try {
            JSONObject data = new JSONObject(json);
            if (data.has("error")) return name + "\n" + data.getString("error");
            String report = String.format(Locale.ROOT, "%s%n%s%n%d frames  ·  %.1f FPS%nMedian %.3f ms  ·  P95 %.3f ms%nGL error 0x%04X",
                    name, data.getString("renderer"), data.getInt("frames"), data.getDouble("fps"),
                    data.getDouble("medianFrameMs"), data.getDouble("p95FrameMs"), data.getInt("glError"));
            int redundantCalls = data.optInt("redundantCallsPerFrame", -1);
            if (redundantCalls >= 0) report += "\nRedundant calls per frame: " + redundantCalls;
            return report;
        } catch (JSONException error) {
            return name + "\nInvalid test report";
        }
    }

    private void showTraceReport(String json) {
        try {
            JSONObject data = new JSONObject(json);
            if (data.has("error")) {
                showResult("Trace replay\n" + data.getString("error"));
                return;
            }
            String summary = data.getString("name") + "\n"
                    + (data.getBoolean("passed") ? "Replay complete" : "Replay failed")
                    + "\n" + data.getString("message");
            String resultFile = data.getString("resultPath");
            if (!resultFile.isEmpty()) summary += "\nResult: " + resultFile;
            showResult(summary);
            showSnapshot(data.getString("actualPath"));
        } catch (JSONException error) {
            showResult("Invalid trace replay report");
        }
    }

    private void showSnapshot(String path) {
        Bitmap image = null;
        if (path != null && !path.isEmpty()) {
            BitmapFactory.Options options = new BitmapFactory.Options();
            options.inJustDecodeBounds = true;
            BitmapFactory.decodeFile(path, options);
            options.inJustDecodeBounds = false;
            options.inSampleSize = 1;
            while (Math.max(options.outWidth, options.outHeight) / options.inSampleSize > FRAME_WIDTH) {
                options.inSampleSize *= 2;
            }
            image = BitmapFactory.decodeFile(path, options);
        }
        snapshotPath = image == null ? null : path;
        snapshot.setImageBitmap(image);
        snapshot.setVisibility(image == null ? View.GONE : View.VISIBLE);
    }

    private void showResult(String text) {
        result = text;
        report.setText(text);
    }

    private TextView text(String value, int size) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setPadding(0, dp(8), 0, dp(4));
        return view;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
