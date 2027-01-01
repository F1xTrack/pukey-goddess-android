package com.nativeruntimetest;

import android.annotation.TargetApi;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.os.Process;
import android.os.StatFs;
import android.provider.MediaStore;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Открытый диагностический логгер сессии: пишет потоковый текстовый файл
 * {@code session_<yyyyMMdd_HHmmss>_pid<pid>.txt} в
 * {@code Documents/PukeyAdmin/logs} (API 29+, через MediaStore без разрешений)
 * либо в app-private {@code getExternalFilesDir("logs")} на API 26-28/fallback.
 *
 * Ловит: заголовок сессии, прошлые причины выхода процесса (API 30+),
 * необработанные Java-исключения и строки {@code logcat --pid} этого процесса.
 * Нативный crash-handler подключается через {@code nativeAttachCrashFd}.
 *
 * Модуль не содержит секретов и личных путей; любая ошибка внутри глушится.
 */
public final class CrashFileLogger {
    private static final String LOG_SUBDIR = "PukeyAdmin/logs";
    private static final String LOG_DIR_NAME = "logs";
    private static final int MAX_TRACE_BYTES = 4096;
    private static final int MAX_EXIT_REASONS = 5;
    private static final long FLUSH_INTERVAL_MS = 250L;

    private static final Object LOCK = new Object();
    private static final AtomicBoolean STARTED = new AtomicBoolean(false);

    // Ссылки держим статически: GC не должен закрыть fd под нами.
    private static ParcelFileDescriptor sPfd;
    private static FileOutputStream sOut;
    private static String sFileName;
    private static volatile boolean sDirty;

    private CrashFileLogger() {
    }

    /** Идемпотентная инициализация. Никогда не бросает наружу. */
    public static void init(Context context) {
        if (context == null) {
            return;
        }
        if (!STARTED.compareAndSet(false, true)) {
            return;
        }
        Context app;
        try {
            Context appCtx = context.getApplicationContext();
            app = appCtx != null ? appCtx : context;
        } catch (Throwable ignored) {
            app = context;
        }
        try {
            openSink(app);
        } catch (Throwable ignored) {
            // Нет файла — остальные шаги безопасно деградируют в no-op.
        }
        try {
            attachNativeFd();
        } catch (Throwable ignored) {
        }
        try {
            writeHeader(app);
        } catch (Throwable ignored) {
        }
        try {
            writeHistoricalExitReasons(app);
        } catch (Throwable ignored) {
        }
        try {
            installUncaughtHandler();
        } catch (Throwable ignored) {
        }
        try {
            startLogcatCollector();
        } catch (Throwable ignored) {
        }
        try {
            startFlushThread();
        } catch (Throwable ignored) {
        }
        flushNow(false);
    }

    /** Публичная точка для прямых диагностических записей из Java. */
    public static void log(String message) {
        if (message == null) {
            return;
        }
        writeLine(message);
    }

    private static String nowStamp() {
        return new SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(new Date());
    }

    private static String nowIso() {
        return new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss.SSSZ", Locale.US)
                .format(new Date());
    }

    private static void openSink(Context context) {
        String fileName = "session_" + nowStamp() + "_pid" + Process.myPid() + ".txt";
        sFileName = fileName;

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            if (openViaMediaStore(context, fileName)) {
                return;
            }
        }
        openViaFile(context, fileName);
    }

    private static boolean openViaMediaStore(Context context, String fileName) {
        Uri uri = null;
        try {
            ContentResolver resolver = context.getContentResolver();
            ContentValues values = new ContentValues();
            values.put(MediaStore.MediaColumns.DISPLAY_NAME, fileName);
            values.put(MediaStore.MediaColumns.MIME_TYPE, "text/plain");
            values.put(MediaStore.MediaColumns.RELATIVE_PATH,
                    Environment.DIRECTORY_DOCUMENTS + "/" + LOG_SUBDIR);
            uri = resolver.insert(MediaStore.Files.getContentUri("external"), values);
            if (uri == null) {
                return false;
            }
            ParcelFileDescriptor pfd = null;
            try {
                pfd = resolver.openFileDescriptor(uri, "wa");
            } catch (Throwable ignored) {
                pfd = null;
            }
            if (pfd == null) {
                try {
                    pfd = resolver.openFileDescriptor(uri, "rw");
                } catch (Throwable ignored) {
                    pfd = null;
                }
            }
            if (pfd == null) {
                try {
                    resolver.delete(uri, null, null);
                } catch (Throwable ignored) {
                }
                return false;
            }
            FileOutputStream fos = new FileOutputStream(pfd.getFileDescriptor());
            synchronized (LOCK) {
                sPfd = pfd;
                sOut = fos;
            }
            return true;
        } catch (Throwable ignored) {
            if (uri != null) {
                try {
                    context.getContentResolver().delete(uri, null, null);
                } catch (Throwable ignored2) {
                }
            }
            return false;
        }
    }

    private static void openViaFile(Context context, String fileName) {
        try {
            File dir = null;
            try {
                dir = context.getExternalFilesDir(LOG_DIR_NAME);
            } catch (Throwable ignored) {
                dir = null;
            }
            if (dir == null) {
                dir = new File(context.getFilesDir(), LOG_DIR_NAME);
            }
            if (!dir.exists() && !dir.mkdirs() && !dir.isDirectory()) {
                return;
            }
            File file = new File(dir, fileName);
            ParcelFileDescriptor pfd = ParcelFileDescriptor.open(file,
                    ParcelFileDescriptor.MODE_WRITE_ONLY
                            | ParcelFileDescriptor.MODE_CREATE
                            | ParcelFileDescriptor.MODE_APPEND);
            FileOutputStream fos = new FileOutputStream(pfd.getFileDescriptor());
            synchronized (LOCK) {
                sPfd = pfd;
                sOut = fos;
            }
        } catch (Throwable ignored) {
        }
    }

    private static void attachNativeFd() {
        ParcelFileDescriptor pfd;
        synchronized (LOCK) {
            pfd = sPfd;
        }
        if (pfd == null) {
            return;
        }
        try {
            System.loadLibrary("nativeruntime");
        } catch (Throwable ignored) {
            return;
        }
        try {
            nativeAttachCrashFd(pfd.getFd());
        } catch (Throwable ignored) {
        }
    }

    private static native void nativeAttachCrashFd(int fd);

    @SuppressWarnings("deprecation")
    private static void writeHeader(Context context) {
        StringBuilder sb = new StringBuilder(1024);
        sb.append("=== PUKEY SESSION LOG ===\n");
        sb.append("file: ").append(sFileName).append('\n');
        sb.append("started_at: ").append(nowIso()).append('\n');
        sb.append("pid: ").append(Process.myPid()).append('\n');
        sb.append("manufacturer: ").append(safe(Build.MANUFACTURER)).append('\n');
        sb.append("model: ").append(safe(Build.MODEL)).append('\n');
        sb.append("device: ").append(safe(Build.DEVICE)).append('\n');
        sb.append("android_release: ").append(safe(Build.VERSION.RELEASE)).append('\n');
        sb.append("sdk_int: ").append(Build.VERSION.SDK_INT).append('\n');
        sb.append("abis: ").append(joinAbis()).append('\n');

        try {
            PackageManager pm = context.getPackageManager();
            PackageInfo pi = pm.getPackageInfo(context.getPackageName(), 0);
            long versionCode = Build.VERSION.SDK_INT >= Build.VERSION_CODES.P
                    ? pi.getLongVersionCode()
                    : (long) pi.versionCode;
            sb.append("version_name: ").append(safe(pi.versionName)).append('\n');
            sb.append("version_code: ").append(versionCode).append('\n');
        } catch (Throwable ignored) {
            sb.append("version_name: unknown\n");
            sb.append("version_code: unknown\n");
        }

        try {
            File schema = new File(new File(new File(context.getFilesDir(), "pukey_data"),
                    "conv"), "schema.bin");
            boolean exists = schema.isFile();
            sb.append("schema_bin: ").append(exists ? "present" : "absent");
            if (exists) {
                sb.append(" size=").append(schema.length());
            }
            sb.append('\n');
        } catch (Throwable ignored) {
            sb.append("schema_bin: unknown\n");
        }

        try {
            StatFs stat = new StatFs(context.getFilesDir().getAbsolutePath());
            sb.append("storage_free_bytes: ").append(stat.getAvailableBytes()).append('\n');
            sb.append("storage_total_bytes: ").append(stat.getTotalBytes()).append('\n');
        } catch (Throwable ignored) {
            sb.append("storage_free_bytes: unknown\n");
        }

        sb.append("logcat_pid_filter: ").append("yes").append('\n');
        sb.append("=== END HEADER ===\n");
        writeRaw(sb.toString());
        flushNow(false);
    }

    private static String safe(String value) {
        return value == null ? "unknown" : value;
    }

    private static String joinAbis() {
        try {
            String[] abis = Build.SUPPORTED_ABIS;
            if (abis == null || abis.length == 0) {
                return "unknown";
            }
            StringBuilder sb = new StringBuilder();
            for (int i = 0; i < abis.length; i++) {
                if (i > 0) {
                    sb.append(',');
                }
                sb.append(abis[i]);
            }
            return sb.toString();
        } catch (Throwable ignored) {
            return "unknown";
        }
    }

    private static void writeHistoricalExitReasons(Context context) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            return;
        }
        try {
            HistoricalExitReader.append(context);
        } catch (Throwable ignored) {
        }
    }

    /** Изолировано в отдельном классе: ссылки на API 30 не грузятся на старых ОС. */
    @TargetApi(Build.VERSION_CODES.R)
    private static final class HistoricalExitReader {
        private HistoricalExitReader() {
        }

        static void append(Context context) {
            StringBuilder sb = new StringBuilder(2048);
            sb.append("=== HISTORICAL EXIT REASONS (last ")
                    .append(MAX_EXIT_REASONS).append(") ===\n");
            ActivityManager am = (ActivityManager) context.getSystemService(
                    Context.ACTIVITY_SERVICE);
            List<ApplicationExitInfo> list = am == null ? null
                    : am.getHistoricalProcessExitReasons(context.getPackageName(), 0,
                            MAX_EXIT_REASONS);
            if (list == null || list.isEmpty()) {
                sb.append("none\n");
            } else {
                int index = 0;
                for (ApplicationExitInfo info : list) {
                    index++;
                    if (info == null) {
                        continue;
                    }
                    sb.append('#').append(index)
                            .append(" timestamp=").append(info.getTimestamp())
                            .append(" reason=").append(reasonName(info.getReason()))
                            .append("(").append(info.getReason()).append(')')
                            .append(" status=").append(info.getStatus())
                            .append(" importance=").append(info.getImportance())
                            .append(" pid=").append(info.getPid())
                            .append(" process=").append(safe(info.getProcessName()))
                            .append('\n');
                    String desc = info.getDescription();
                    if (desc != null && !desc.isEmpty()) {
                        sb.append("  description: ").append(sanitize(desc)).append('\n');
                    }
                    appendTrace(sb, info);
                }
            }
            sb.append("=== END HISTORICAL ===\n");
            writeRaw(sb.toString());
            flushNow(false);
        }

        private static void appendTrace(StringBuilder sb, ApplicationExitInfo info) {
            InputStream in = null;
            try {
                in = info.getTraceInputStream();
                if (in == null) {
                    return;
                }
                byte[] buf = new byte[MAX_TRACE_BYTES];
                int total = 0;
                while (total < MAX_TRACE_BYTES) {
                    int n = in.read(buf, total, MAX_TRACE_BYTES - total);
                    if (n <= 0) {
                        break;
                    }
                    total += n;
                }
                if (total <= 0) {
                    return;
                }
                sb.append("  --- trace (").append(total).append(" bytes) ---\n");
                sb.append(sanitize(new String(buf, 0, total, StandardCharsets.UTF_8)));
                if (!sb.toString().endsWith("\n")) {
                    sb.append('\n');
                }
                sb.append("  --- end trace ---\n");
            } catch (Throwable ignored) {
            } finally {
                if (in != null) {
                    try {
                        in.close();
                    } catch (Throwable ignored) {
                    }
                }
            }
        }

        private static String reasonName(int reason) {
            switch (reason) {
                case ApplicationExitInfo.REASON_EXIT_SELF:
                    return "EXIT_SELF";
                case ApplicationExitInfo.REASON_SIGNALED:
                    return "SIGNALED";
                case ApplicationExitInfo.REASON_LOW_MEMORY:
                    return "LOW_MEMORY";
                case ApplicationExitInfo.REASON_CRASH:
                    return "CRASH";
                case ApplicationExitInfo.REASON_CRASH_NATIVE:
                    return "CRASH_NATIVE";
                case ApplicationExitInfo.REASON_ANR:
                    return "ANR";
                case ApplicationExitInfo.REASON_INITIALIZATION_FAILURE:
                    return "INITIALIZATION_FAILURE";
                case ApplicationExitInfo.REASON_PERMISSION_CHANGE:
                    return "PERMISSION_CHANGE";
                case ApplicationExitInfo.REASON_USER_REQUESTED:
                    return "USER_REQUESTED";
                case ApplicationExitInfo.REASON_USER_STOPPED:
                    return "USER_STOPPED";
                case ApplicationExitInfo.REASON_DEPENDENCY_DIED:
                    return "DEPENDENCY_DIED";
                case ApplicationExitInfo.REASON_OTHER:
                    return "OTHER";
                case ApplicationExitInfo.REASON_FREEZER:
                    return "FREEZER";
                case ApplicationExitInfo.REASON_PACKAGE_STATE_CHANGE:
                    return "PACKAGE_STATE_CHANGE";
                case ApplicationExitInfo.REASON_PACKAGE_UPDATED:
                    return "PACKAGE_UPDATED";
                default:
                    return "UNKNOWN";
            }
        }
    }

    private static String sanitize(String text) {
        if (text == null) {
            return "";
        }
        StringBuilder sb = new StringBuilder(text.length());
        for (int i = 0; i < text.length(); i++) {
            char c = text.charAt(i);
            if (c == '\n' || c == '\r' || c == '\t' || (c >= 0x20 && c < 0x7f)) {
                sb.append(c);
            } else {
                sb.append('.');
            }
        }
        return sb.toString();
    }

    private static void installUncaughtHandler() {
        final Thread.UncaughtExceptionHandler previous =
                Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
            @Override
            public void uncaughtException(Thread t, Throwable e) {
                try {
                    StringWriter sw = new StringWriter(1024);
                    PrintWriter pw = new PrintWriter(sw);
                    pw.println("=== JAVA UNCAUGHT EXCEPTION ===");
                    pw.println("time: " + nowIso());
                    pw.println("thread: " + (t != null ? t.getName() : "null")
                            + " id=" + (t != null ? t.getId() : -1L));
                    if (e != null) {
                        e.printStackTrace(pw);
                    } else {
                        pw.println("throwable=null");
                    }
                    pw.flush();
                    writeRaw(sw.toString());
                    flushNow(true);
                } catch (Throwable ignored) {
                }
                if (previous != null) {
                    previous.uncaughtException(t, e);
                } else {
                    try {
                        Process.killProcess(Process.myPid());
                    } catch (Throwable ignored) {
                    }
                    try {
                        System.exit(10);
                    } catch (Throwable ignored) {
                    }
                }
            }
        });
    }

    private static void startLogcatCollector() throws IOException {
        final java.lang.Process proc = Runtime.getRuntime().exec(new String[] {
                "logcat", "--pid=" + Process.myPid(), "-v", "threadtime"
        });

        Thread errDrain = new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    InputStream err = proc.getErrorStream();
                    if (err == null) {
                        return;
                    }
                    BufferedReader reader = new BufferedReader(
                            new InputStreamReader(err, StandardCharsets.UTF_8));
                    String line;
                    while ((line = reader.readLine()) != null) {
                        writeLine("logcat-stderr: " + line);
                    }
                } catch (Throwable ignored) {
                }
            }
        }, "PukeyLogcatErr");
        errDrain.setDaemon(true);
        errDrain.start();

        Thread collector = new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    InputStream in = proc.getInputStream();
                    if (in == null) {
                        return;
                    }
                    BufferedReader reader = new BufferedReader(
                            new InputStreamReader(in, StandardCharsets.UTF_8));
                    String line;
                    while ((line = reader.readLine()) != null) {
                        writeLine(line);
                        if (isUrgent(line)) {
                            flushNow(false);
                        }
                    }
                } catch (Throwable ignored) {
                }
            }
        }, "PukeyLogcat");
        collector.setDaemon(true);
        collector.start();
    }

    private static boolean isUrgent(String line) {
        if (line == null) {
            return false;
        }
        return line.contains(" E ") || line.contains(" F ")
                || line.contains("FATAL") || line.contains("GLES_STATS")
                || line.contains("PukeyEngine");
    }

    private static void startFlushThread() {
        Thread flusher = new Thread(new Runnable() {
            @Override
            public void run() {
                while (true) {
                    try {
                        Thread.sleep(FLUSH_INTERVAL_MS);
                    } catch (InterruptedException ignored) {
                        return;
                    }
                    if (sDirty) {
                        flushNow(false);
                    }
                }
            }
        }, "PukeyLogFlush");
        flusher.setDaemon(true);
        flusher.start();
    }

    private static void writeLine(String line) {
        writeRaw(line + "\n");
    }

    private static void writeRaw(String text) {
        synchronized (LOCK) {
            if (sOut == null || text == null) {
                return;
            }
            try {
                sOut.write(text.getBytes(StandardCharsets.UTF_8));
                sDirty = true;
            } catch (Throwable ignored) {
            }
        }
    }

    private static void flushNow(boolean sync) {
        synchronized (LOCK) {
            if (sOut == null) {
                return;
            }
            try {
                sOut.flush();
                sDirty = false;
            } catch (Throwable ignored) {
            }
            if (sync && sPfd != null) {
                try {
                    sPfd.getFileDescriptor().sync();
                } catch (Throwable ignored) {
                }
            }
        }
    }
}
