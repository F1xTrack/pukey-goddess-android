package com.nativeruntimetest;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.Intent;
import android.net.Uri;
import android.opengl.EGL14;
import android.opengl.EGLContext;
import android.opengl.GLSurfaceView;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Display;
import android.view.KeyEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.Choreographer;
import android.util.Log;
import android.widget.Button;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicLong;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

public final class MainActivity extends Activity {
    private static final int REQ_PICK_TREE = 1001;
    private static final SafDataImporter.SteamConverter STEAM_CONVERTER =
            new SafDataImporter.SteamConverter() {
                @Override
                public String generateSchema(File exe, File schema) {
                    return NativeEngine.generateSchemaFromExe(
                            exe.getAbsolutePath(), schema.getAbsolutePath(), null);
                }

                @Override
                public String bake(File data, SafDataImporter.ConversionProgress progress) {
                    return NativeEngine.bakeLighting(data.getAbsolutePath(), progress::onProgress);
                }
            };

    private TouchRouterLayout router;
    private TouchGLSurfaceView glView;
    private GamepadOverlayView overlayView;
    private View startPanel;
    private Button pickButton;
    private TextView statusView;
    private NativeRenderer renderer;
    private EglLifecycleGuard eglGuard;

    private volatile boolean contextLostMessageShown;

    private final GamepadMapper gamepad = new GamepadMapper();
    private final AtomicBoolean importCancelled = new AtomicBoolean();
    private final ExecutorService ioExecutor = Executors.newSingleThreadExecutor();

    private volatile boolean destroyed;
    private volatile boolean activityResumed;
    private volatile boolean enginePaused;
    private volatile int eglGeneration;
    private volatile boolean eglContextLost;
    private boolean engineActive;

    // Choreographer-based request scheduling (30/60/120, at most one per callback).
    private Choreographer choreographer;
    private Choreographer.FrameCallback frameCallback;
    private volatile boolean callbackRegistered;
    private final Present60Scheduler presentScheduler = new Present60Scheduler(60.0);

    // Независимый от GLES_STATS агрегат (не swap/presented).
    private final AtomicLong telemetryRequests = new AtomicLong();
    private final AtomicLong telemetryDrawCompleted = new AtomicLong();
    // Реальные callback Choreographer (vsync) за окно агрегата: позволяют
    // отличить внешний троттлинг до 30 Гц от ошибки планировщика.
    private final AtomicLong telemetryVsyncCallbacks = new AtomicLong();
    private final AtomicLong telemetryVsyncMaxGapNanos = new AtomicLong();
    private long lastVsyncFrameTimeNanos; // только UI-поток (Choreographer callback)
    private volatile long telemetryWindowStartNanos = System.nanoTime();
    private boolean importing;
    private SafDataImporter.BakeControl importBake;
    private boolean overlayVisible = true;
    private boolean smartOverlay = true;
    private static final long UI_CONTEXT_POLL_MS = 150L;
    private int targetFps = 60;
    private boolean quitHandled;
    private volatile NativeEngine.QuitGate quitGate;

    private static long currentContextHandle() {
        EGLContext current = EGL14.eglGetCurrentContext();
        return current == null || EGL14.EGL_NO_CONTEXT.equals(current) ? 0L : current.getNativeHandle();
    }
    private int uiContext;
    private String uiLanguage = "";
    private UiContext.Labels labels = UiContext.labels("en");
    private Handler uiHandler;
    private final Runnable uiContextPoll = new Runnable() {
        @Override
        public void run() {
            if (destroyed || !engineActive) {
                return;
            }
            pollUiContext();
            if (!destroyed && engineActive && uiHandler != null) {
                uiHandler.postDelayed(this, UI_CONTEXT_POLL_MS);
            }
        }
    };
    private int importSeq;
    private Uri pendingTreeUri;
    private int pendingGrantModes;
    private volatile float preferredRefreshRate;
    private static final int REQ_PICK_STANDBY = 1002;
    private final AtomicBoolean standbyRepairCancelled = new AtomicBoolean();
    private File standbyDataDir;
    private boolean standbyPromptShown;
    private boolean standbyRepairRunning;
    private int standbySeq;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                lp.layoutInDisplayCutoutMode =
                        WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
            } else {
                lp.layoutInDisplayCutoutMode =
                        WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            }
            getWindow().setAttributes(lp);
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            // True edge-to-edge: the GL surface spans the full 2400x1080 panel;
            // the engine letterboxes 16:9 inside with black pillarbox bars.
            getWindow().setDecorFitsSystemWindows(false);
        }
        File filesDir = getFilesDir();
        if (filesDir != null) {
            NativeFiles.setSaveDir(filesDir.getAbsolutePath());
        }
        setContentView(R.layout.activity_main);
        applyTestDimBrightness();

        router = findViewById(R.id.touch_router);
        glView = findViewById(R.id.gl_view);
        overlayView = findViewById(R.id.gamepad_overlay);
        startPanel = findViewById(R.id.start_panel);
        pickButton = findViewById(R.id.pick_button);
        statusView = findViewById(R.id.status_view);

        glView.setEGLContextClientVersion(3);
        glView.setEGLConfigChooser(8, 8, 8, 8, 24, 0);
        // Keep the EGL context across ordinary pause/resume. This is only an optimization:
        // onSurfaceCreated below still detects a genuinely new context generation.
        glView.setPreserveEGLContextOnPause(true);
        renderer = new NativeRenderer();
        eglGuard = new EglLifecycleGuard(new EglLifecycleGuard.Actions() {
            @Override
            public boolean isNativeReady() {
                return renderer != null && renderer.isInitialized() && !eglContextLost && !eglGuard.isContextLost();
            }

            @Override
            public boolean initEngine(int w, int h) {
                long context = currentContextHandle();
                if (context == 0L) {
                    Log.e("NativeRuntimeTest", "Engine init without current EGL context");
                    return false;
                }
                if (NativeEngine.init(w, h)) {
                    NativeEngine.resize(w, h);
                    renderer.engineReady = true;
                    renderer.engineInitialized = true;
                    quitGate = new NativeEngine.QuitGate(context);
                    // Settings are loaded in native init, not when the Activity is created.
                    runOnUiThread(() -> {
                        if (!destroyed && engineActive && !quitGate.started()) {
                            applyTargetFps(NativeEngine.getTargetFps());
                        }
                    });
                    return true;
                }
                return false;
            }

            @Override
            public void resizeEngine(int w, int h) {
                NativeEngine.resize(w, h);
            }

            @Override
            public void resumeEngine() {
                NativeEngine.resume();
            }

            @Override
            public void pauseEngine() {
                NativeEngine.pause();
            }

            @Override
            public void shutdownEngine() {
                // Quit belongs to the last draw, never retry it on the UI thread.
                if (quitGate != null && !quitGate.started()) {
                    if (!NativeEngine.isQuitRequested()) {
                        NativeEngine.shutdown();
                    }
                }
            }

            @Override
            public void notifyContextLost() {
                runOnUiThread(() -> handleEglContextLost());
            }

            @Override
            public void notifyEngineInitFailed(String message) {
                runOnUiThread(() -> {
                    renderer.engineFailed = true;
                    String error = NativeEngine.lastError();
                    onEngineInitFailed(error);
                });
            }
        });
        eglGuard.onCreate();
        glView.setRenderer(renderer);
        glView.setRenderMode(GLSurfaceView.RENDERMODE_WHEN_DIRTY);
        glView.setFocusable(true);
        glView.setFocusableInTouchMode(true);
        glView.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override
            public void surfaceCreated(SurfaceHolder holder) {
                applySurfaceFrameRate(preferredRefreshRate);
            }

            @Override
            public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
            }

            @Override
            public void surfaceDestroyed(SurfaceHolder holder) {
            }
        });
        choreographer = Choreographer.getInstance();
        presentScheduler.setTargetHz(targetFps);
        applyRefreshPolicy();

        uiHandler = new Handler(Looper.getMainLooper());
        overlayView.setSmartMode(smartOverlay);
        overlayView.setLabels(labels);
        overlayView.setLocalActionListener(new GamepadOverlayView.LocalActionListener() {
            @Override
            public void onHideOverlay() {
                toggleOverlay();
            }

            @Override
            public void onShowOverlay() {
                showOverlay();
            }

            @Override
            public void onToggleSmartMode() {
                smartOverlay = !smartOverlay;
                overlayView.setSmartMode(smartOverlay);
                overlayView.resetMask();
                applyButtons();
            }
        });
        overlayView.setOnMaskChangedListener(mask -> applyButtons());
        pickButton.setOnClickListener(v -> {
            if (importing) {
                skipImportLighting();
            } else {
                launchFolderPicker();
            }
        });
        applyLabels();

        if (filesDir != null && SafDataImporter.hasImportedData(filesDir)) {
            String dataDir = SafDataImporter.getDataDir(filesDir).getAbsolutePath();
            standbyDataDir = new File(dataDir);
            AndroidVideoPlayer.setDataRootDir(dataDir);
            if (NativeFiles.setDataRootDir(dataDir)) {
                boolean hasLegacyMovieDir = new File(standbyDataDir, "conv/Movie").isDirectory();
                if (!hasLegacyMovieDir || StandbyRepair.isComplete(standbyDataDir)) {
                    enterEngineMode();
                } else {
                    promptStandbyRepair();
                }
            } else {
                showStartPanel(getString(R.string.status_data_root_failed));
            }
        } else {
            showStartPanel(getString(R.string.status_no_data));
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        activityResumed = true;
        if (engineActive) {
            eglGuard.onResume();
            enginePaused = eglGuard.isEnginePaused() || eglContextLost || eglGuard.isContextLost();
            enterImmersiveMode();
            startUiContextPoll();
        } else {
            NativeBridge.resume();
        }
        applyRefreshPolicy();
        presentScheduler.resume(System.nanoTime());
        resetPresentationTelemetry();
        applyTestDimBrightness();
        glView.onResume();
        registerFrameCallback();
    }

    @Override
    protected void onPause() {
        activityResumed = false;
        enginePaused = true;
        stopUiContextPoll();
        unregisterFrameCallback();
        presentScheduler.pause();
        NativeInput.reset();
        gamepad.clear();
        uiContext = 0;
        if (router != null) {
            router.cancelActiveTouches();
        }
        glView.setUiContext(0);
        overlayView.setUiContext(0);
        overlayView.resetMask();
        // Quiesce any in-flight final frame before touching audio/video from UI.
        glView.onPause();
        if (engineActive) {
            if (quitGate == null || !quitGate.started()) {
                eglGuard.onPause();
            }
        } else {
            NativeBridge.pause();
        }
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        destroyed = true;
        standbyRepairCancelled.set(true);
        standbySeq++;
        standbyRepairRunning = false;
        stopUiContextPoll();
        unregisterFrameCallback();
        presentScheduler.reset();
        importCancelled.set(true);
        if (importBake != null) {
            importBake.requestSkip();
        }
        importSeq++;
        ioExecutor.shutdownNow();
        NativeInput.reset();
        if (router != null) {
            router.setRoutingEnabled(false);
        }
        if (engineActive) {
            engineActive = false;
        }
        eglGuard.onDestroy();
        releaseTreeGrant();
        super.onDestroy();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (engineActive && event != null) {
            int action = event.getAction();
            if (action == KeyEvent.ACTION_DOWN || action == KeyEvent.ACTION_UP) {
                int keyCode = event.getKeyCode();
                if (GamepadMapper.buttonBit(keyCode) != 0) {
                    if (action == KeyEvent.ACTION_DOWN) {
                        gamepad.onKeyDown(keyCode);
                    } else {
                        gamepad.onKeyUp(keyCode);
                    }
                    applyButtons();
                    return true;
                }
            }
        }
        return super.dispatchKeyEvent(event);
    }

    private final class NativeRenderer implements GLSurfaceView.Renderer {
        private volatile boolean engineMode;
        private volatile boolean engineInitialized;
        private int surfaceWidth;
        private int surfaceHeight;
        private boolean engineReady;
        private boolean engineFailed;
        private boolean lastEngineMode;
        private boolean testSurfaceReady;

        void setEngineMode(boolean enabled) {
            engineMode = enabled;
        }

        boolean isInitialized() {
            return engineInitialized;
        }

        private void syncMode() {
            if (lastEngineMode != engineMode) {
                lastEngineMode = engineMode;
                engineReady = false;
                engineFailed = false;
                testSurfaceReady = false;
            }
        }

        @Override
        public void onSurfaceCreated(GL10 gl, EGLConfig config) {
            // GLSurfaceView calls this when an EGL context is actually created.
            // With preserveEGLContextOnPause this is skipped for a preserved context,
            // so a call after the first one means the old GL objects are gone.
            eglGeneration++;
            if (eglGeneration > 1) {
                handleEglContextLost();
            }
            eglGuard.onSurfaceCreated();
            lastEngineMode = engineMode;
            engineReady = false;
            engineFailed = false;
            testSurfaceReady = false;
            if (!engineMode && !eglContextLost) {
                NativeBridge.surfaceCreated();
                testSurfaceReady = true;
            }
        }

        @Override
        public void onSurfaceChanged(GL10 gl, int width, int height) {
            surfaceWidth = width;
            surfaceHeight = height;
            syncMode();
            eglGuard.onSurfaceChanged(width, height);
            // Темп больше не задаётся частотой выбранного режима: только
            // реальные frameTimeNanos; здесь лишь сброс фазы/генерации.
            presentScheduler.resetPacing(System.nanoTime());
            if (!engineMode) {
                if (!testSurfaceReady) {
                    NativeBridge.surfaceCreated();
                    testSurfaceReady = true;
                }
                NativeBridge.surfaceChanged(width, height);
            } else if (engineReady) {
                // Resize is handled by eglGuard.onSurfaceChanged when native is ready.
            }
        }

        @Override
        public void onDrawFrame(GL10 gl) {
            if (quitGate != null && quitGate.started()) {
                return;
            }
            syncMode();
            if (eglContextLost || MainActivity.this.eglGuard.isContextLost()) {
                MainActivity.this.handleEglContextLost();
                return;
            }
            if (!engineMode) {
                if (!testSurfaceReady && surfaceWidth > 0 && surfaceHeight > 0) {
                    NativeBridge.surfaceCreated();
                    NativeBridge.surfaceChanged(surfaceWidth, surfaceHeight);
                    testSurfaceReady = true;
                }
                NativeBridge.drawFrame();
                return;
            }
            if (engineFailed) {
                return;
            }
            MainActivity.this.eglGuard.onDrawFrame(surfaceWidth, surfaceHeight);
            enginePaused = MainActivity.this.eglGuard.isEnginePaused();
            if (!engineReady || enginePaused) {
                return;
            }
            // Surface callbacks can initialize/resume EGL without a scheduled game frame.
            if (!presentScheduler.renderPendingFrame(NativeEngine::frame)) {
                return;
            }
            if (NativeEngine.isQuitRequested()) {
                if (quitGate.close(currentContextHandle(), () -> {
                    NativeEngine.shutdown();
                    AndroidVideoPlayer.releaseSharedGl();
                })) {
                    engineReady = false;
                    engineInitialized = false;
                    runOnUiThread(MainActivity.this::handleQuitRequested);
                } else {
                    Log.e("NativeRuntimeTest", "Quit rejected: not the owning GL thread/context");
                    runOnUiThread(MainActivity.this::handleEglContextLost);
                }
                return;
            }
            recordGameDraw();
        }
    }

    private void resetPresentationTelemetry() {
        telemetryRequests.set(0L);
        telemetryDrawCompleted.set(0L);
        telemetryVsyncCallbacks.set(0L);
        telemetryVsyncMaxGapNanos.set(0L);
        lastVsyncFrameTimeNanos = 0L;
        telemetryWindowStartNanos = System.nanoTime();
    }

    // Completed game draws, not swaps or compositor presentations.
    private void recordGameDraw() {
        telemetryDrawCompleted.incrementAndGet();
        long nowNanos = System.nanoTime();
        long elapsed = nowNanos - telemetryWindowStartNanos;
        if (elapsed < 5_000_000_000L) {
            return;
        }
        double seconds = elapsed / 1_000_000_000.0;
        long reqCount = telemetryRequests.getAndSet(0L);
        long doneCount = telemetryDrawCompleted.getAndSet(0L);
        long vsyncCallbacks = telemetryVsyncCallbacks.getAndSet(0L);
        long vsyncMaxGapNs = telemetryVsyncMaxGapNanos.getAndSet(0L);
        Log.i("PukeyPresent", "PRESENT_AGGREGATE: requests_per_s=" + reqCount / seconds
                + " completed_onDrawFrame_per_s=" + doneCount / seconds
                + " preferred_display_hz=" + preferredRefreshRate
                + " window_s=" + seconds
                + " requests=" + reqCount
                + " completed_onDrawFrame=" + doneCount
                + " vsync_callbacks=" + vsyncCallbacks
                + " vsync_callbacks_per_s=" + vsyncCallbacks / seconds
                + " vsync_max_gap_ms=" + (vsyncMaxGapNs / 1_000_000.0));
        telemetryWindowStartNanos = nowNanos;
    }

    private void handleEglContextLost() {
        eglContextLost = true;
        AndroidVideoPlayer.setGlContextLost(true);
        presentScheduler.pause();
        unregisterFrameCallback();
        if (!contextLostMessageShown) {
            contextLostMessageShown = true;
            setStatus("Графический контекст потерян. Рендеринг приостановлен. Перезапустите приложение для продолжения. Прогресс сохранён.");
        }
    }

    private void onEngineInitFailed(String message) {
        if (destroyed) {
            return;
        }
        engineActive = false;
        stopUiContextPoll();
        uiContext = 0;
        NativeInput.reset();
        gamepad.clear();
        overlayView.resetMask();
        glView.setUiContext(0);
        overlayView.setUiContext(0);
        overlayView.setVisibility(View.GONE);
        if (router != null) {
            router.setRoutingEnabled(false);
        }
        // Fall back to the test scene so a later retry re-enters engine mode cleanly.
        glView.setEngineMode(false);
        renderer.setEngineMode(false);
        exitImmersiveMode();
        String text = (message == null || message.isEmpty())
                ? getString(R.string.status_engine_init_failed)
                : getString(R.string.status_engine_init_failed_detail, message);
        showStartPanel(text);
    }

    private void showStartPanel(String statusText) {
        startPanel.setVisibility(View.VISIBLE);
        overlayView.setVisibility(View.GONE);
        if (router != null) {
            router.setRoutingEnabled(false);
        }
        pickButton.setEnabled(!importing);
        if (statusText != null) {
            setStatus(statusText);
        }
    }

    private void registerFrameCallback() {
        if (destroyed || choreographer == null || frameCallback != null || callbackRegistered) {
            return;
        }
        frameCallback = new Choreographer.FrameCallback() {
            @Override
            public void doFrame(long frameTimeNanos) {
                if (destroyed) {
                    frameCallback = null;
                    callbackRegistered = false;
                    return;
                }
                if (!eglGuard.mayScheduleCallback(destroyed, eglContextLost, engineActive, enginePaused)) {
                    frameCallback = null;
                    callbackRegistered = false;
                    lastVsyncFrameTimeNanos = 0L;
                    return;
                }
                long prevVsync = lastVsyncFrameTimeNanos;
                lastVsyncFrameTimeNanos = frameTimeNanos;
                if (prevVsync != 0L && frameTimeNanos > prevVsync) {
                    long gap = frameTimeNanos - prevVsync;
                    long cur = telemetryVsyncMaxGapNanos.get();
                    while (gap > cur && !telemetryVsyncMaxGapNanos.compareAndSet(cur, gap)) {
                        cur = telemetryVsyncMaxGapNanos.get();
                    }
                }
                telemetryVsyncCallbacks.incrementAndGet();
                long requestToken = presentScheduler.tryRequestToken(frameTimeNanos);
                if (requestToken != 0L) {
                    telemetryRequests.incrementAndGet();
                    if (glView != null) {
                        glView.requestRender();
                    }
                }
                // Планируем следующий callback (без дублирования).
                frameCallback = null;
                callbackRegistered = false;
                registerFrameCallback();
            }
        };
        callbackRegistered = true;
        choreographer.postFrameCallback(frameCallback);
    }

    private void unregisterFrameCallback() {
        if (choreographer != null && frameCallback != null) {
            choreographer.removeFrameCallback(frameCallback);
        }
        frameCallback = null;
        callbackRegistered = false;
        lastVsyncFrameTimeNanos = 0L;
    }

    /**
     * Opt-in только для отладочных запусков: при extra
     * com.nativeruntimetest.TEST_DIM=true затемняет только окно Activity.
     * Системная яркость и другие окна не меняются.
     */
    private void applyTestDimBrightness() {
        boolean debuggable = (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        boolean dim = debuggable && getIntent() != null
                && getIntent().getBooleanExtra("com.nativeruntimetest.TEST_DIM", false);
        Window window = getWindow();
        if (window == null) {
            return;
        }
        WindowManager.LayoutParams lp = window.getAttributes();
        lp.screenBrightness = dim
                ? WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_OFF
                : WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE;
        window.setAttributes(lp);
    }

    private void enterEngineMode() {
        if (destroyed || engineActive) {
            return;
        }
        engineActive = true;
        overlayVisible = true;
        uiContext = 0;
        uiLanguage = "";
        NativeInput.reset();
        gamepad.clear();
        overlayView.setVisibility(View.VISIBLE);
        overlayView.setSmartMode(smartOverlay);
        overlayView.setUiContext(0);
        overlayView.resetMask();
        startPanel.setVisibility(View.GONE);
        glView.setEngineMode(true);
        glView.setUiContext(0);
        resetPresentationTelemetry();
        renderer.setEngineMode(true);
        applyOverlayVisibility();
        applyButtons();
        if (router != null) {
            router.setRoutingEnabled(true);
        }
        enterImmersiveMode();
        startUiContextPoll();
        if (activityResumed) {
            eglGuard.onResume();
            enginePaused = eglGuard.isEnginePaused() || eglContextLost || eglGuard.isContextLost();
            applyRefreshPolicy();
            presentScheduler.resume(System.nanoTime());
            registerFrameCallback();
            if (glView != null) {
                glView.requestRender();
            }
        }
    }

    /**
     * Overlay stays VISIBLE in engine mode; hiding switches it to collapsed mode
     * (compact top-right mini-button drawn by GamepadOverlayView, no system Button).
     */
    private void applyOverlayVisibility() {
        if (overlayView == null) {
            return;
        }
        overlayView.setVisibility(engineActive ? View.VISIBLE : View.GONE);
        overlayView.setCollapsed(!overlayVisible);
    }

    // ------------------------------------------------------------------ UI context polling / labels

    private void applyLabels() {
        labels = UiContext.labels(uiLanguage);
        if (overlayView != null) {
            overlayView.setLabels(labels);
        }
    }

    private void pollUiContext() {
        if (!engineActive || destroyed || uiContextPoll == null) {
            return;
        }
        // A prior Activity's native quit flag is not an exit request for this one.
        if (quitGate == null) {
            return;
        }
        if (NativeEngine.isQuitRequested()) {
            if (quitGate.complete()) handleQuitRequested();
            return;
        }
        int fps = NativeEngine.getTargetFps();
        if (fps != targetFps) {
            applyTargetFps(fps);
        }
        String lang = NativeEngine.getLanguageCode();
        if (!lang.equals(uiLanguage)) {
            uiLanguage = lang;
            applyLabels();
        }
        int ctx = NativeEngine.getUiContext();
        if (ctx != uiContext) {
            uiContext = ctx;
            if (overlayView != null) {
                // setUiContext() itself releases only the buttons that disappeared and
                // keeps a held left stick (WALK -> WALK|CONFIRM); never resetMask() here.
                overlayView.setUiContext(ctx);
            }
            if (glView != null) {
                glView.setUiContext(ctx);
            }
            applyButtons();
        }
    }

    private void startUiContextPoll() {
        if (uiHandler == null || destroyed || !engineActive) {
            return;
        }
        uiHandler.removeCallbacks(uiContextPoll);
        uiHandler.post(uiContextPoll);
    }

    private void stopUiContextPoll() {
        if (uiHandler != null) {
            uiHandler.removeCallbacks(uiContextPoll);
        }
    }

    /**
     * Applies the game's Frame Rate setting (30 / 60 / 120) live: updates the
     * scheduler target and re-picks the display mode (120 Hz vs 60 Hz) without
     * restarting the engine.
     */
    private void applyTargetFps(int fps) {
        int clamped = (fps == 30 || fps == 60 || fps == 120) ? fps : 60;
        targetFps = clamped;
        presentScheduler.setTargetHz(clamped);
        if (!destroyed) {
            applyRefreshPolicy();
        }
    }

    /** Quit Game requested by the engine: stop rendering and close the activity. */
    private void handleQuitRequested() {
        if (quitHandled || destroyed) {
            return;
        }
        quitHandled = true;
        engineActive = false;
        stopUiContextPoll();
        unregisterFrameCallback();
        presentScheduler.pause();
        NativeInput.reset();
        if (router != null) {
            router.setRoutingEnabled(false);
        }
        if (isFinishing()) {
            return;
        }
        try {
            finishAndRemoveTask();
        } catch (RuntimeException ignored) {
            finish();
        }
    }

    private void toggleOverlay() {
        if (!engineActive) {
            return;
        }
        overlayVisible = !overlayVisible;
        applyOverlayVisibility();
        if (!overlayVisible) {
            overlayView.resetMask();
            applyButtons();
        }
    }

    private void showOverlay() {
        if (!engineActive) {
            return;
        }
        overlayVisible = true;
        applyOverlayVisibility();
        applyButtons();
    }

    private void applyButtons() {
        if (!engineActive) {
            return;
        }
        NativeInput.setButtons(gamepad.mask() | overlayView.getMask());
    }

    private void enterImmersiveMode() {
        Window window = getWindow();
        if (window == null) {
            return;
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsetsController controller = window.getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
                controller.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            applyLegacyImmersive(window.getDecorView());
        }
    }

    /**
     * Picks a display mode at the current physical resolution: first exact 60 Hz,
     * then a compatible multiple of 60 Hz (e.g. 120 Hz), never 30 Hz if a better
     * matching mode exists; otherwise falls back to RefreshPolicy. Requests the
     * matching frame rate on the GL surface. Never changes system settings,
     * power-save mode or the display's resolution.
     */
    @SuppressWarnings("deprecation")
    private void applyRefreshPolicy() {
        Window window = getWindow();
        if (window == null) {
            return;
        }
        Display display = window.getWindowManager().getDefaultDisplay();
        if (display == null) {
            return;
        }
        Display.Mode[] rawModes = display.getSupportedModes();
        Display.Mode current = display.getMode();
        if (rawModes == null || current == null) {
            return;
        }
        RefreshPolicy.Mode[] modes = new RefreshPolicy.Mode[rawModes.length];
        for (int i = 0; i < rawModes.length; i++) {
            Display.Mode m = rawModes[i];
            modes[i] = new RefreshPolicy.Mode(
                    m.getModeId(), m.getPhysicalWidth(), m.getPhysicalHeight(), m.getRefreshRate());
        }
        float rate = current.getRefreshRate();
        int preferred = preferredCompatibleModeId(
                rawModes, current.getPhysicalWidth(), current.getPhysicalHeight(), targetFps);
        if (preferred == RefreshPolicy.NO_MODE_CHANGE) {
            preferred = RefreshPolicy.preferredDisplayModeId(
                    modes, current.getModeId(), current.getPhysicalWidth(), current.getPhysicalHeight());
        }
        if (preferred != RefreshPolicy.NO_MODE_CHANGE) {
            WindowManager.LayoutParams lp = window.getAttributes();
            if (lp.preferredDisplayModeId != preferred) {
                lp.preferredDisplayModeId = preferred;
                window.setAttributes(lp);
            }
            for (Display.Mode m : rawModes) {
                if (m.getModeId() == preferred) {
                    rate = m.getRefreshRate();
                    break;
                }
            }
        }
        preferredRefreshRate = rate;
        // Present60Scheduler темпирует только по реальным frameTimeNanos,
        // частота режима в него не передаётся (нет двойного масштабирования).
        applySurfaceFrameRate(rate);
    }

    /**
     * Picks a display mode at the current physical resolution for the requested target
     * FPS: targetFps >= 90 prefers the fastest mode in 90..120 Hz (120 Hz on SM-G988B);
     * targetFps <= 60 prefers exact 60 Hz, then a 60 Hz multiple (120 Hz). Never picks
     * 30 Hz when a better matching mode exists. Returns NO_MODE_CHANGE when none fits.
     */
    private static int preferredCompatibleModeId(Display.Mode[] rawModes,
            int physicalWidth, int physicalHeight, int targetFps) {
        if (rawModes == null || physicalWidth <= 0 || physicalHeight <= 0) {
            return RefreshPolicy.NO_MODE_CHANGE;
        }
        final double tol = RefreshPolicy.REFRESH_TOLERANCE_HZ;
        int bestId = RefreshPolicy.NO_MODE_CHANGE;
        double bestHz = 0.0;
        boolean bestExact60 = false;
        boolean highTarget = targetFps >= 90;
        for (Display.Mode m : rawModes) {
            if (m == null || m.getModeId() < 0
                    || m.getPhysicalWidth() != physicalWidth
                    || m.getPhysicalHeight() != physicalHeight) {
                continue;
            }
            double hz = m.getRefreshRate();
            if (!Double.isFinite(hz) || hz <= 0.0
                    || hz > RefreshPolicy.TARGET_REFRESH_HZ + tol) {
                continue;
            }
            if (highTarget) {
                if (hz + tol < 90.0) {
                    continue;
                }
                if (bestId == RefreshPolicy.NO_MODE_CHANGE
                        || hz > bestHz + 1e-9
                        || (Math.abs(hz - bestHz) <= 1e-9 && m.getModeId() < bestId)) {
                    bestId = m.getModeId();
                    bestHz = hz;
                }
                continue;
            }
            double k = Math.round(hz / Present60Scheduler.TARGET_HZ);
            if (k < 1.0
                    || Math.abs(hz - k * Present60Scheduler.TARGET_HZ) > tol) {
                continue;
            }
            boolean exact60 = (k == 1.0);
            if (bestId == RefreshPolicy.NO_MODE_CHANGE
                    || (exact60 && !bestExact60)
                    || (exact60 == bestExact60
                            && (hz < bestHz - 1e-9
                                    || (Math.abs(hz - bestHz) <= 1e-9 && m.getModeId() < bestId)))) {
                bestId = m.getModeId();
                bestHz = hz;
                bestExact60 = exact60;
            }
        }
        return bestId;
    }

    private void applySurfaceFrameRate(float rate) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R || glView == null || rate <= 0.0f) {
            return;
        }
        Surface surface = glView.getHolder().getSurface();
        if (surface != null && surface.isValid()) {
            try {
                surface.setFrameRate(rate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
            } catch (RuntimeException ignored) {
                // Surface can be torn down concurrently during lifecycle transitions.
            }
        }
    }

    @SuppressWarnings("deprecation")
    private static void applyLegacyImmersive(View decorView) {
        decorView.setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    private void exitImmersiveMode() {
        Window window = getWindow();
        if (window == null) {
            return;
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsetsController controller = window.getInsetsController();
            if (controller != null) {
                controller.show(WindowInsets.Type.systemBars());
            }
        } else {
            clearLegacyImmersive(window.getDecorView());
        }
    }

    @SuppressWarnings("deprecation")
    private static void clearLegacyImmersive(View decorView) {
        decorView.setSystemUiVisibility(View.SYSTEM_UI_FLAG_VISIBLE);
    }

    private void launchFolderPicker() {
        if (importing) {
            return;
        }
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION
                | Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);
        try {
            startActivityForResult(intent, REQ_PICK_TREE);
        } catch (ActivityNotFoundException e) {
            setStatus(getString(R.string.status_picker_unavailable));
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_PICK_STANDBY) {
            handleStandbyPickResult(resultCode, data);
            return;
        }
        if (requestCode != REQ_PICK_TREE) {
            return;
        }
        Uri uri = (resultCode == RESULT_OK && data != null) ? data.getData() : null;
        if (uri == null) {
            if (!importing && !engineActive) {
                setStatus(getString(R.string.status_cancelled));
            }
            return;
        }
        if (destroyed || importing) {
            return;
        }
        int grantModes = takeTreeGrant(uri);
        releaseTreeGrant();
        pendingTreeUri = uri;
        pendingGrantModes = grantModes;
        startImport(uri);
    }

    private int takeTreeGrant(Uri uri) {
        int modes = Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
        try {
            getContentResolver().takePersistableUriPermission(uri, modes);
            return modes;
        } catch (SecurityException e) {
            try {
                getContentResolver().takePersistableUriPermission(uri,
                        Intent.FLAG_GRANT_READ_URI_PERMISSION);
                return Intent.FLAG_GRANT_READ_URI_PERMISSION;
            } catch (SecurityException ignored) {
                // The transient grant from the picker stays valid for this session.
                return 0;
            }
        }
    }

    private void releaseTreeGrant() {
        Uri uri = pendingTreeUri;
        int modes = pendingGrantModes;
        pendingTreeUri = null;
        pendingGrantModes = 0;
        if (uri == null || modes == 0) {
            return;
        }
        try {
            getContentResolver().releasePersistableUriPermission(uri, modes);
        } catch (SecurityException ignored) {
            // Grant already gone or not persisted.
        }
    }

    private void startImport(Uri uri) {
        final File filesDir = getFilesDir();
        if (filesDir == null) {
            setStatus(getString(R.string.status_storage_unavailable));
            releaseTreeGrant();
            return;
        }
        final Context appContext = getApplicationContext();
        final int seq = ++importSeq;
        importing = true;
        importCancelled.set(false);
        final SafDataImporter.BakeControl bake = new SafDataImporter.BakeControl(
                NativeEngine::cancelConversion);
        importBake = bake;
        pickButton.setEnabled(false);
        setStatus(getString(R.string.status_import_started));
        ioExecutor.execute(() -> {
            SafDataImporter.ImportResult result = SafDataImporter.importFromTree(
                    appContext, uri, filesDir, importCancelled, new SafDataImporter.ProgressListener() {
                        @Override
                        public void onProgress(int copied, int total, String relPath) {
                            runOnUiThread(() -> onImportProgress(seq, copied, total));
                        }

                        @Override
                        public void onBakeProgress(int percent) {
                            runOnUiThread(() -> onImportBakeProgress(seq, percent));
                        }

                        @Override
                        public void onBakeFinished() {
                            runOnUiThread(() -> onImportBakeFinished(seq));
                        }
                    }, STEAM_CONVERTER, bake);
            runOnUiThread(() -> onImportFinished(seq, uri, filesDir, result));
        });
    }

    private void onImportProgress(int seq, int copied, int total) {
        if (destroyed || seq != importSeq || !importing) {
            return;
        }
        setStatus(getString(R.string.status_import_progress, copied, total));
    }

    private void onImportBakeProgress(int seq, int percent) {
        if (destroyed || seq != importSeq || !importing || importBake.isSkipped()) {
            return;
        }
        pickButton.setText(R.string.skip_import_light);
        pickButton.setEnabled(true);
        setStatus(getString(R.string.status_import_bake, percent));
    }

    private void onImportBakeFinished(int seq) {
        if (destroyed || seq != importSeq || !importing) {
            return;
        }
        pickButton.setEnabled(false);
        pickButton.setText(R.string.choose_folder);
        setStatus(getString(R.string.status_import_verifying));
    }

    private void skipImportLighting() {
        if (importBake != null && importBake.requestSkip()) {
            pickButton.setEnabled(false);
            setStatus(getString(R.string.status_import_skip_light));
        }
    }

    private void onImportFinished(int seq, Uri uri, File filesDir,
                                  SafDataImporter.ImportResult result) {
        if (destroyed || seq != importSeq) {
            return;
        }
        importing = false;
        importBake = null;
        pickButton.setText(R.string.choose_folder);
        pickButton.setEnabled(true);
        if (result == null || !result.ok) {
            String message = (result != null && result.message != null && !result.message.isEmpty())
                    ? result.message : getString(R.string.status_import_failed);
            setStatus(message);
            releaseTreeGrant();
            return;
        }
        if (!SafDataImporter.hasImportedData(filesDir)) {
            setStatus(getString(R.string.status_import_verify_failed));
            releaseTreeGrant();
            return;
        }
        if (result.targetDir == null || !NativeFiles.setDataRootDir(result.targetDir)) {
            setStatus(getString(R.string.status_data_root_failed));
            releaseTreeGrant();
            return;
        }
        AndroidVideoPlayer.setDataRootDir(result.targetDir);
        setStatus(getString(R.string.status_import_done));
        showDeleteSourceDialog(uri);
    }

    private void showDeleteSourceDialog(Uri uri) {
        if (destroyed || isFinishing()) {
            keepSourceAndStartEngine();
            return;
        }
        new AlertDialog.Builder(this)
                .setTitle(R.string.delete_source_title)
                .setMessage(R.string.delete_source_message)
                .setNegativeButton(R.string.delete_source_keep, (dialog, which) -> {
                    dialog.dismiss();
                    keepSourceAndStartEngine();
                })
                .setPositiveButton(R.string.delete_source_delete, (dialog, which) -> {
                    dialog.dismiss();
                    startDeleteSource(uri);
                })
                .setOnCancelListener(dialog -> keepSourceAndStartEngine())
                .show();
    }

    private void keepSourceAndStartEngine() {
        if (destroyed) {
            return;
        }
        releaseTreeGrant();
        enterEngineMode();
    }

    private void startDeleteSource(Uri uri) {
        final File filesDir = getFilesDir();
        final Context appContext = getApplicationContext();
        setStatus(getString(R.string.status_deleting_source));
        ioExecutor.execute(() -> {
            boolean deleted = filesDir != null
                    && SafDataImporter.deleteSourceTreeAfterVerifiedImport(
                            appContext, uri, filesDir);
            runOnUiThread(() -> onDeleteSourceFinished(deleted));
        });
    }

    private void onDeleteSourceFinished(boolean deleted) {
        releaseTreeGrant();
        if (destroyed) {
            return;
        }
        if (!deleted) {
            String message = getString(R.string.delete_source_failed);
            Toast.makeText(this, message, Toast.LENGTH_LONG).show();
            setStatus(message);
        }
        enterEngineMode();
    }

    // ------------------------------------------------------------------ STANDBY repair

    private void promptStandbyRepair() {
        if (standbyPromptShown || standbyRepairRunning || destroyed || engineActive
                || isFinishing() || standbyDataDir == null) {
            return;
        }
        standbyPromptShown = true;
        showStandbyChoice(null);
    }

    private void showStandbyChoice(String statusText) {
        if (destroyed || isFinishing() || engineActive || standbyDataDir == null) {
            return;
        }
        final int missing = StandbyRepair.countMissing(standbyDataDir);
        if (missing == 0) {
            continueAfterStandby();
            return;
        }
        if (startPanel != null) {
            startPanel.setVisibility(View.GONE);
        }
        if (statusText != null) {
            setStatus(statusText);
        }
        new AlertDialog.Builder(this)
                .setTitle(R.string.standby_missing_title)
                .setMessage(getString(R.string.standby_missing_message, missing, StandbyRepair.COUNT)
                        + (statusText != null && !statusText.isEmpty() ? "\n\n" + statusText : ""))
                .setPositiveButton(R.string.standby_pick_folder, (dialog, which) -> launchStandbyPicker())
                .setNegativeButton(R.string.standby_continue_without,
                        (dialog, which) -> continueAfterStandby())
                .setOnCancelListener(dialog -> continueAfterStandby())
                .show();
    }

    private void launchStandbyPicker() {
        if (destroyed || isFinishing() || engineActive) {
            return;
        }
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        try {
            startActivityForResult(intent, REQ_PICK_STANDBY);
        } catch (ActivityNotFoundException e) {
            showStandbyChoice(getString(R.string.standby_picker_missing));
        }
    }

    private void handleStandbyPickResult(int resultCode, Intent data) {
        if (destroyed || isFinishing() || engineActive || standbyRepairRunning) {
            return;
        }
        Uri uri = (resultCode == RESULT_OK && data != null) ? data.getData() : null;
        if (uri == null) {
            showStandbyChoice(getString(R.string.standby_folder_not_selected));
            return;
        }
        startStandbyRepair(uri);
    }

    private void startStandbyRepair(final Uri uri) {
        final File dataDir = standbyDataDir;
        if (dataDir == null || destroyed || isFinishing() || engineActive || standbyRepairRunning) {
            return;
        }
        standbyRepairRunning = true;
        standbyRepairCancelled.set(false);
        final int seq = ++standbySeq;
        setStatus(getString(R.string.standby_repairing));
        final Context appContext = getApplicationContext();
        try {
            ioExecutor.execute(() -> {
                StandbyRepair.Result result;
                try {
                    result = StandbyRepairAndroid.repair(appContext, uri, dataDir,
                            standbyRepairCancelled);
                } catch (Throwable t) {
                    int missing = StandbyRepair.countMissing(dataDir);
                    result = new StandbyRepair.Result(StandbyRepair.Status.ERROR,
                            missing, 0, missing, getString(R.string.standby_repair_error));
                }
                final StandbyRepair.Result finalResult = result;
                runOnUiThread(() -> onStandbyRepairFinished(seq, finalResult));
            });
        } catch (RuntimeException e) {
            standbyRepairRunning = false;
            showStandbyChoice(getString(R.string.standby_repair_start_failed));
        }
    }

    private void onStandbyRepairFinished(int seq, StandbyRepair.Result result) {
        standbyRepairRunning = false;
        if (destroyed || isFinishing() || seq != standbySeq || engineActive) {
            return;
        }
        if (result == null || result.status == StandbyRepair.Status.CANCELLED) {
            return;
        }
        if (result.allPresent()) {
            setStatus(getString(R.string.standby_repaired, result.copied));
            continueAfterStandby();
            return;
        }
        String detail = result.message == null || result.message.isEmpty()
                ? "" : result.message;
        showStandbyChoice(getString(R.string.standby_repair_incomplete, result.missingAfter, detail));
    }

    private void continueAfterStandby() {
        if (destroyed || isFinishing() || engineActive) {
            return;
        }
        standbyPromptShown = true;
        enterEngineMode();
    }

    private void setStatus(String text) {
        if (statusView == null) {
            return;
        }
        statusView.setText(text);
    }
}
