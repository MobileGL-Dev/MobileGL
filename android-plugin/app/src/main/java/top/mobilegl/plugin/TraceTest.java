package top.mobilegl.plugin;

import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.util.ArrayList;

import org.json.JSONObject;

final class TraceTest {
    private static final String OUTPUT_DIRECTORY = "test-trace-replay";
    private static final String INPUT_FILENAME = "input.trace";
    private static final String TRANSPORT = "MOBILEGL_TRANSPORT";
    private static final String SERVER_PATH = "MOBILEGL_IPC_SERVER_PATH";

    private TraceTest() {}

    static String run(Context context, Uri source, Bundle overrides) throws Exception {
        if (!"content".equals(source.getScheme())) throw new IOException("Select a document from the file picker");

        File output = outputDirectory(context);
        Files.createDirectories(output.toPath());
        File[] files = output.listFiles();
        if (files == null) throw new IOException("Trace output directory unavailable");
        for (File file : files) Files.deleteIfExists(file.toPath());
        File input = new File(output, INPUT_FILENAME);
        try {
            copyDocument(context, source, input);
            if (overrides == null) overrides = new Bundle();
            String backend = overrides.getString(ServerEnvironment.BACKEND);
            if (backend == null) backend = context.getString(R.string.mobilegl_default_backend);
            System.loadLibrary("trace_replay_runner");
            Result result = nativeReplay(input.getAbsolutePath(), output.getAbsolutePath(), backend,
                    environment(context, overrides));
            if (result == null) throw new IOException("Trace replay returned no result");
            return new JSONObject().put("name", displayName(context, source)).put("passed", result.passed)
                    .put("message", result.message).put("actualPath", existingPath(result.actualPath))
                    .put("resultPath", existingPath(result.resultPath)).toString();
        } finally {
            discardInput(context);
        }
    }

    private static File outputDirectory(Context context) {
        return new File(context.getCacheDir(), OUTPUT_DIRECTORY);
    }

    static void discardInput(Context context) {
        new File(outputDirectory(context), INPUT_FILENAME).delete();
    }

    private static String existingPath(String path) {
        return new File(path).isFile() ? path : "";
    }

    private static String displayName(Context context, Uri source) {
        try (Cursor cursor = context.getContentResolver().query(source,
                new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                String name = cursor.getString(0);
                if (name != null && !name.isEmpty()) return name.substring(0, Math.min(name.length(), 256));
            }
        } catch (RuntimeException ignored) {
        }
        return "Trace replay";
    }

    private static void copyDocument(Context context, Uri source, File input) throws IOException {
        // The native parser opens a regular file twice. A document provider can return a pipe.
        try (FileOutputStream output = new FileOutputStream(input);
                InputStream stream = context.getContentResolver().openInputStream(source)) {
            if (stream == null) throw new IOException("Document provider did not open the file");
            byte[] buffer = new byte[128 * 1024];
            for (int count; (count = stream.read(buffer)) != -1;) output.write(buffer, 0, count);
        } catch (IOException | SecurityException failure) {
            throw new IOException("Unable to read the selected trace: " + failure.getMessage(), failure);
        }
        if (input.length() == 0) throw new IOException("The selected trace is empty");
    }

    private static String[] environment(Context context, Bundle overrides) {
        ArrayList<String> entries = new ArrayList<>();
        for (String name : overrides.keySet()) {
            String value = overrides.getString(name);
            entries.add(value == null ? name : name + "=" + value);
        }
        if (overrides.containsKey(ServerEnvironment.BACKEND)) entries.add(TestService.BACKEND_ENV_PRIORITY + "=1");
        if ("spawn".equalsIgnoreCase(overrides.getString(TRANSPORT)) && !overrides.containsKey(SERVER_PATH)) {
            File server = new File(context.getApplicationInfo().nativeLibraryDir, "libMobileGLServer.so");
            entries.add(SERVER_PATH + "=" + server.getAbsolutePath());
        }
        return entries.toArray(new String[0]);
    }

    private static native Result nativeReplay(String input, String output, String backend, String[] environment);

    private static final class Result {
        final boolean passed;
        final String message;
        final String actualPath;
        final String resultPath;

        Result(boolean passed, String message, String actualPath, String resultPath) {
            this.passed = passed;
            this.message = message;
            this.actualPath = actualPath;
            this.resultPath = resultPath;
        }
    }
}
