package com.nativeruntimetest;

import android.graphics.SurfaceTexture;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.media.MediaCodec;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.os.Environment;
import android.opengl.EGL14;
import android.opengl.EGLContext;
import android.opengl.GLES11Ext;
import android.opengl.GLES20;
import android.opengl.GLES30;
import android.os.Process;
import android.util.Log;
import android.view.Surface;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;
import java.util.ArrayList;

/**
 * Аппаратный видеоплеер движка (JNI из engine/gfx/pk_video.c).
 *
 * Один ролик за раз, все вызовы идут с GL-потока игры (там же текущий GL-контекст):
 * MediaExtractor + аппаратный MediaCodec (video/avc) выводят кадры в
 * Surface(SurfaceTexture) -> GL_TEXTURE_EXTERNAL_OES, а update() блитит новый кадр
 * через FBO в обычную GL_TEXTURE_2D, которую движок рисует как любую текстуру UI/мира.
 * Звуковая дорожка (AAC) декодируется своим MediaCodec в отдельном потоке и пишется
 * в AudioTrack (без блокировки GL-потока).
 *
 * Формат результата update(): бит 0 = в текстуру записан новый кадр,
 * бит 1 = ролик ещё играет (0 = закончил); 0 = плеер закрыт.
 */
public final class AndroidVideoPlayer {
    private static final String TAG = "PukeyEngine";
    private static final int STATUS_FRESH = 1;
    private static final int STATUS_PLAYING = 2;
    private static final int GL_VERTEX_ARRAY_BINDING = 0x85B5;
    private static final int GL_TEXTURE_BINDING_EXTERNAL_OES = 0x8D67;

    private static final String VERT_SRC =
            "attribute vec2 aPos;\n" +
            "attribute vec2 aUV;\n" +
            "varying vec2 vTex;\n" +
            "void main() {\n" +
            "  gl_Position = vec4(aPos, 0.0, 1.0);\n" +
            "  vTex = aUV;\n" +
            "}\n";

    /* ESSL 1.00 + GL_OES_EGL_image_external: работает и на Mali, и на Adreno в ES 3.0 контексте.
     * uMtx = матрица SurfaceTexture (ориентация/обрезка буфера кодека). Квад перевёрнут по V, чтобы
     * v=0 целевой текстуры была верхней строкой кадра (так движок и семплит текстуру видео). */
    private static final String FRAG_SRC =
            "#extension GL_OES_EGL_image_external : require\n" +
            "precision highp float;\n" +
            "varying vec2 vTex;\n" +
            "uniform samplerExternalOES sTex;\n" +
            "uniform mat4 uMtx;\n" +
            "void main() {\n" +
            "  vec2 uv = (uMtx * vec4(vTex, 0.0, 1.0)).xy;\n" +
            "  vec4 c = texture2D(sTex, uv);\n" +
            "  gl_FragColor = vec4(c.rgb, 1.0);\n" +
            "}\n";

    private static Player sPlayer;
    // GL thread owns the list. Workers never need the player monitor to exit.
    private static final ArrayList<AudioLoop> retiring = new ArrayList<>();
    private static volatile boolean releaseFailed; // sticky: ownership is now uncertain
    private static volatile boolean glContextLost;
    private static volatile String sDataRootDir;
    /* Время последнего update(): если движок перестал звать update (пауза/фон), звук встаёт. */
    private static volatile long sLastVideoUpdateNs = System.nanoTime();

    private AndroidVideoPlayer() {
    }

    /** JNI: открыть ролик (путь движка "ux0:data/pukey/..." или абсолютный). Возвращает id текстуры GL_TEXTURE_2D или 0. */
    public static synchronized int open(String path, boolean loop) {
        return openSource(path, loop, false, 0, 0, 0);
    }

    // JNI: -1 is reserved for an absent loose file, not a decoder/GL failure.
    private static synchronized int openIfPresent(String path, boolean loop) {
        return openSource(path, loop, false, 0, 0, -1);
    }

    public static synchronized int openRange(String path, long offset, long length, boolean loop) {
        return openSource(path, loop, true, offset, length, 0);
    }

    private static int openSource(String path, boolean loop, boolean ranged,
                                  long offset, long length, int missingResult) {
        closeLocked();
        sLastVideoUpdateNs = System.nanoTime();
        try {
            String real = resolvePath(path);
            if (real == null) {
                if (missingResult == 0) Log.w(TAG, "video: arquivo nao encontrado: " + path);
                return missingResult;
            }
            Player p = new Player(loop);
            sPlayer = p;
            p.init(ranged ? new Source(real, offset, length) : new Source(real));
            Log.i(TAG, "video: aberto " + real + " " + p.width + "x" + p.height
                    + " dur=" + p.durationMs + "ms loop=" + loop + " audio=" + (p.audio != null));
            return p.tex2d;
        } catch (Throwable t) {
            Log.w(TAG, "video: falha ao abrir " + path, t);
            closeLocked();
            return 0;
        }
    }

    static final class Source {
        private final String path;
        private final boolean ranged;
        private final long offset, length;

        Source(String path) {
            this.path = path;
            ranged = false;
            offset = length = 0;
        }

        Source(String path, long offset, long length) {
            this.path = path;
            ranged = true;
            this.offset = offset;
            this.length = length;
        }

        void setOn(MediaExtractor extractor) throws IOException {
            if (!ranged) {
                extractor.setDataSource(path);
                return;
            }
            if (offset < 0 || length <= 0) throw new IOException("invalid PAK video range");
            try (FileInputStream file = new FileInputStream(path)) {
                long size = file.getChannel().size();
                if (offset > size || length > size - offset) {
                    throw new IOException("PAK video range exceeds file size");
                }
                // MediaExtractor retains its own reference; the caller can close this FD on return.
                extractor.setDataSource(file.getFD(), offset, length);
            }
        }
    }

    /** JNI: обслужить один кадр движка. Бит 0 = новый кадр в текстуре, бит 1 = ещё играет. */
    public static synchronized int update() {
        if (glContextLost) {
            return 0;
        }
        long now = System.nanoTime();
        sLastVideoUpdateNs = now;
        Player p = sPlayer;
        if (p == null) {
            return 0;
        }
        try {
            p.lastUpdateNs = now;
            return p.update();
        } catch (Throwable t) {
            Log.w(TAG, "video: erro no quadro", t);
            closeLocked();
            return 0;
        }
    }

    public static void setGlContextLost(boolean lost) {
        glContextLost = lost;
        if (lost) {
            /* os objetos GL pertencem ao contexto morto: nao usar nem apagar (glDelete) depois */
            sGl = null;
        }
    }

    public static boolean isGlContextLost() {
        return glContextLost;
    }

    /**
     * JNI (pk_video_keep / troca de clipe): transfere a textura do ultimo quadro para o motor.
     * close() deixa de ve-la como dona (nao apaga); o motor passa a ser o dono e devolve com
     * deleteTexture(). 0 = sem quadro valido ou contexto perdido.
     */
    public static synchronized int detachTexture() {
        if (glContextLost) {
            return 0;
        }
        Player p = sPlayer;
        if (p == null || p.tex2d == 0 || p.fbo == 0) {
            return 0;
        }
        int t = p.tex2d;
        p.tex2d = 0;   /* owned by the engine from now on */
        return t;
    }

    /** JNI: apaga uma textura GL_TEXTURE_2D destacada pelo motor (pk_video_keep(NULL) / quadro velho). */
    public static synchronized void deleteTexture(int tex) {
        if (tex == 0 || glContextLost) {
            return;
        }
        int[] t = { tex };
        GLES20.glDeleteTextures(1, t, 0);
    }

    public static void setDataRootDir(String dir) {
        sDataRootDir = (dir == null || dir.isEmpty()) ? null : dir;
    }

    /** JNI: пауза/продолжение (меню паузы). */
    public static synchronized void setPaused(boolean on) {
        Player p = sPlayer;
        if (p != null) {
            p.setPaused(on);
        }
    }

    /** JNI: закрыть ролик и освободить кодер, SurfaceTexture, GL-объекты и звук. */
    public static synchronized void close() {
        closeLocked();
    }

    /** Terminal JNI call on the owning GL thread, including after an ordinary close. */
    public static synchronized boolean shutdown() {
        if (glContextLost) return false;
        closeLocked();
        releaseSharedGl(); // MainActivity's subsequent release is idempotent
        sLastVideoUpdateNs = 0;
        return retiring.isEmpty() && !releaseFailed && sGl == null;
    }

    public static synchronized int getWidth() {
        Player p = sPlayer;
        return p == null ? 0 : p.width;
    }

    public static synchronized int getHeight() {
        Player p = sPlayer;
        return p == null ? 0 : p.height;
    }

    public static synchronized int getDurationMs() {
        Player p = sPlayer;
        return p == null ? 0 : p.durationMs;
    }

    private static void closeLocked() {
        Player p = sPlayer;
        sPlayer = null;
        if (p != null) {
            try {
                p.close();
            } catch (Throwable t) {
                releaseFailed = true;
                Log.w(TAG, "video: erro ao fechar", t);
            }
        }
        retiring.removeIf(worker -> !worker.isAlive());
    }

    /**
     * Движок отдаёт пути вида "ux0:data/pukey/conv/Movie/...mp4" (их резолвит
     * android_files относительно корня данных = files/pukey_data). Настоящий файл
     * ищем в этом корне; если пришёл уже абсолютный путь — берём как есть.
     */
    private static String resolvePath(String p) {
        if (p == null || p.isEmpty()) {
            return null;
        }
        File direct = new File(p);
        if (direct.isAbsolute() && direct.isFile()) {
            return direct.getAbsolutePath();
        }
        String pkg = AndroidVideoPlayer.class.getPackage() != null
                ? AndroidVideoPlayer.class.getPackage().getName() : "com.nativeruntimetest";
        long userId = Process.myUid() / 100000L;
        java.io.File dataDir = Environment.getDataDirectory();
        String[] bases = {
                new java.io.File(dataDir, "user/" + userId + "/" + pkg + "/files/pukey_data").getAbsolutePath(),
                new java.io.File(dataDir, "data/" + pkg + "/files/pukey_data").getAbsolutePath(),
                new java.io.File(dataDir, "user/0/" + pkg + "/files/pukey_data").getAbsolutePath()
        };
        return VideoClock.resolvePath(sDataRootDir, bases, p);
    }

    /**
     * Blit program/quad shared by every Player of the same EGL context: opening a new clip
     * no longer recompiles the shader. Keyed by eglGetCurrentContext(): after a context loss
     * the ids belong to the dead context, so the cache is dropped (without glDelete*) and
     * rebuilt on the new context.
     */
    private static final class SharedGl {
        EGLContext ctx;
        int program;
        int aPos;
        int aUV;
        int uMtx;
        int uTex;
        FloatBuffer quad;
    }

    private static SharedGl sGl;

    /** Terminal cleanup only: ordinary clip changes share this program. */
    static synchronized void releaseSharedGl() {
        SharedGl shared = sGl;
        if (shared == null) return;
        if (sPlayer != null || glContextLost || !shared.ctx.equals(EGL14.eglGetCurrentContext())) {
            Log.w(TAG, "Cannot release video program outside its idle EGL context");
            return;
        }
        GLES20.glDeleteProgram(shared.program);
        sGl = null;
    }

    private static SharedGl sharedGl() throws IOException {
        EGLContext cur = EGL14.eglGetCurrentContext();
        if (cur == null || cur.equals(EGL14.EGL_NO_CONTEXT)) {
            throw new IOException("sem contexto EGL atual");
        }
        if (sGl != null && cur.equals(sGl.ctx)) {
            return sGl;
        }
        sGl = null;
        SharedGl g = new SharedGl();
        g.ctx = cur;
        int vs = compileShader(GLES20.GL_VERTEX_SHADER, VERT_SRC);
        int fs = compileShader(GLES20.GL_FRAGMENT_SHADER, FRAG_SRC);
        int program = GLES20.glCreateProgram();
        if (program == 0) {
            GLES20.glDeleteShader(vs);
            GLES20.glDeleteShader(fs);
            throw new IOException("glCreateProgram");
        }
        GLES20.glAttachShader(program, vs);
        GLES20.glAttachShader(program, fs);
        GLES20.glBindAttribLocation(program, 0, "aPos");
        GLES20.glBindAttribLocation(program, 1, "aUV");
        GLES20.glLinkProgram(program);
        GLES20.glDeleteShader(vs);
        GLES20.glDeleteShader(fs);
        int[] ok = new int[1];
        GLES20.glGetProgramiv(program, GLES20.GL_LINK_STATUS, ok, 0);
        if (ok[0] == 0) {
            String log = GLES20.glGetProgramInfoLog(program);
            GLES20.glDeleteProgram(program);
            throw new IOException("program: " + log);
        }
        g.program = program;
        g.aPos = 0;
        g.aUV = 1;
        g.uMtx = GLES20.glGetUniformLocation(program, "uMtx");
        g.uTex = GLES20.glGetUniformLocation(program, "sTex");
        if (g.uMtx < 0 || g.uTex < 0) {
            GLES20.glDeleteProgram(program);
            throw new IOException("uniformes do blit nao encontrados");
        }
        g.quad = ByteBuffer.allocateDirect(16 * 4).order(ByteOrder.nativeOrder()).asFloatBuffer();
        g.quad.put(new float[]{
                -1f, -1f, 0f, 1f,
                1f, -1f, 1f, 1f,
                -1f, 1f, 0f, 0f,
                1f, 1f, 1f, 0f
        });
        g.quad.position(0);
        sGl = g;
        return g;
    }

    private static int compileShader(int type, String src) throws IOException {
        int sh = GLES20.glCreateShader(type);
        if (sh == 0) {
            throw new IOException("glCreateShader");
        }
        GLES20.glShaderSource(sh, src);
        GLES20.glCompileShader(sh);
        int[] ok = new int[1];
        GLES20.glGetShaderiv(sh, GLES20.GL_COMPILE_STATUS, ok, 0);
        if (ok[0] == 0) {
            String log = GLES20.glGetShaderInfoLog(sh);
            GLES20.glDeleteShader(sh);
            throw new IOException("shader: " + log);
        }
        return sh;
    }

    private static final class Player {
        final boolean loop;
        MediaExtractor extractor;
        MediaCodec codec;
        SurfaceTexture st;
        Surface surface;
        AudioLoop audio;

        int width;
        int height;
        int durationMs;

        int tex2d;
        int oesTex;
        int fbo;
        SharedGl gl;
        boolean hasFrame;
        final int[] tmp = new int[4];
        final float[] stMatrix = new float[16];
        final MediaCodec.BufferInfo bufferInfo = new MediaCodec.BufferInfo();

        volatile boolean frameAvailable;
        volatile boolean closed;
        boolean paused;
        boolean finished;
        boolean inputDone;
        boolean eosPending;
        long eosPendingNs;
        int pendingIdx = -1;
        boolean pendingEos;
        long pendingPtsUs;
        final VideoClock clock = new VideoClock();
        final VideoClock.FrameGate frameGate = new VideoClock.FrameGate();
        final VideoLoopGate loopGate = new VideoLoopGate();
        volatile long lastUpdateNs;
        long lastPresentedPtsNs;
        int frameCount;

        Player(boolean isLoop) {
            this.loop = isLoop;
        }

        private void init(Source source) throws IOException {
            extractor = new MediaExtractor();
            source.setOn(extractor);
            int vtrack = -1;
            MediaFormat vformat = null;
            boolean hasAudio = false;
            int count = extractor.getTrackCount();
            for (int i = 0; i < count; i++) {
                MediaFormat f = extractor.getTrackFormat(i);
                String mime = f.getString(MediaFormat.KEY_MIME);
                if (mime == null) {
                    continue;
                }
                if (vtrack < 0 && mime.startsWith("video/")) {
                    vtrack = i;
                    vformat = f;
                } else if (mime.startsWith("audio/")) {
                    hasAudio = true;
                }
            }
            if (vtrack < 0 || vformat == null) {
                throw new IOException("sem trilha de video");
            }
            width = vformat.getInteger(MediaFormat.KEY_WIDTH);
            height = vformat.getInteger(MediaFormat.KEY_HEIGHT);
            if (vformat.containsKey("crop-left") && vformat.containsKey("crop-right")) {
                int cl = vformat.getInteger("crop-left");
                int cr = vformat.getInteger("crop-right");
                if (cr > cl) {
                    width = cr - cl + 1;
                }
            }
            if (vformat.containsKey("crop-top") && vformat.containsKey("crop-bottom")) {
                int ct = vformat.getInteger("crop-top");
                int cb = vformat.getInteger("crop-bottom");
                if (cb > ct) {
                    height = cb - ct + 1;
                }
            }
            if (width <= 0 || height <= 0) {
                throw new IOException("dimensoes invalidas");
            }
            try {
                if (vformat.containsKey(MediaFormat.KEY_DURATION)) {
                    durationMs = (int) (vformat.getLong(MediaFormat.KEY_DURATION) / 1000L);
                }
            } catch (Throwable ignored) {
                durationMs = 0;
            }
            extractor.selectTrack(vtrack);
            String mime = vformat.getString(MediaFormat.KEY_MIME);
            createGl();
            st = new SurfaceTexture(oesTex);
            st.setDefaultBufferSize(width, height);
            // A queued callback captures this clip only, never the next sPlayer.
            st.setOnFrameAvailableListener(s -> {
                if (!closed) frameAvailable = true;
            });
            surface = new Surface(st);
            codec = MediaCodec.createDecoderByType(mime);
            codec.configure(vformat, surface, null, 0);
            codec.start();
            if (hasAudio) {
                audio = new AudioLoop(source, loop, this);
                audio.start();
            }
        }

        private void createGl() throws IOException {
            gl = sharedGl();   /* shader blit compartilhado do contexto EGL atual */
            GLES20.glGetIntegerv(GLES20.GL_ACTIVE_TEXTURE, tmp, 0);
            int prevActive = tmp[0];
            GLES20.glGetIntegerv(GLES20.GL_FRAMEBUFFER_BINDING, tmp, 0);
            int prevFbo = tmp[0];
            GLES20.glActiveTexture(GLES20.GL_TEXTURE0);
            GLES20.glGetIntegerv(GLES20.GL_TEXTURE_BINDING_2D, tmp, 0);
            int prevTex2d = tmp[0];
            GLES20.glGetIntegerv(GL_TEXTURE_BINDING_EXTERNAL_OES, tmp, 0);
            int prevOes = tmp[0];

            int[] t = new int[1];
            GLES20.glGenTextures(1, t, 0);
            oesTex = t[0];
            GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, oesTex);
            GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR);
            GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR);
            GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE);
            GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE);

            GLES20.glGenTextures(1, t, 0);
            tex2d = t[0];
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, tex2d);
            GLES20.glTexImage2D(GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGBA, width, height, 0,
                    GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, null);
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR);
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR);
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE);
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE);
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, 0);

            GLES20.glGenFramebuffers(1, t, 0);
            fbo = t[0];
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, fbo);
            GLES20.glFramebufferTexture2D(GLES20.GL_FRAMEBUFFER, GLES20.GL_COLOR_ATTACHMENT0,
                    GLES20.GL_TEXTURE_2D, tex2d, 0);
            int status = GLES20.glCheckFramebufferStatus(GLES20.GL_FRAMEBUFFER);
            if (status != GLES20.GL_FRAMEBUFFER_COMPLETE) {
                throw new IOException("FBO incompleto: 0x" + Integer.toHexString(status));
            }

            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, prevFbo);
            GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, prevOes);
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, prevTex2d);
            GLES20.glActiveTexture(prevActive);
        }

        /** Блит OES -> GL_TEXTURE_2D через FBO; состояние GL движка сохраняется и восстанавливается. */
        private boolean blit() {
            SharedGl g = gl != null ? gl : sGl;
            if (g == null || g.program == 0 || fbo == 0 || tex2d == 0 || oesTex == 0) {
                return false;
            }
            GLES20.glGetIntegerv(GLES20.GL_ACTIVE_TEXTURE, tmp, 0);
            int prevActive = tmp[0];
            GLES20.glGetIntegerv(GLES20.GL_FRAMEBUFFER_BINDING, tmp, 0);
            int prevFbo = tmp[0];
            GLES20.glGetIntegerv(GLES20.GL_VIEWPORT, tmp, 0);
            int pvx = tmp[0], pvy = tmp[1], pvw = tmp[2], pvh = tmp[3];
            GLES20.glGetIntegerv(GLES20.GL_CURRENT_PROGRAM, tmp, 0);
            int prevProg = tmp[0];
            GLES20.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, tmp, 0);
            int prevVao = tmp[0];
            GLES20.glGetIntegerv(GLES20.GL_ARRAY_BUFFER_BINDING, tmp, 0);
            int prevBuf = tmp[0];
            GLES20.glGetVertexAttribiv(0, GLES20.GL_VERTEX_ATTRIB_ARRAY_ENABLED, tmp, 0);
            boolean en0 = tmp[0] != 0;
            GLES20.glGetVertexAttribiv(1, GLES20.GL_VERTEX_ATTRIB_ARRAY_ENABLED, tmp, 0);
            boolean en1 = tmp[0] != 0;
            boolean prevScissor = GLES20.glIsEnabled(GLES20.GL_SCISSOR_TEST);
            boolean prevDepth = GLES20.glIsEnabled(GLES20.GL_DEPTH_TEST);
            boolean prevBlend = GLES20.glIsEnabled(GLES20.GL_BLEND);
            boolean prevCull = GLES20.glIsEnabled(GLES20.GL_CULL_FACE);

            GLES20.glActiveTexture(GLES20.GL_TEXTURE0);
            GLES20.glGetIntegerv(GLES20.GL_TEXTURE_BINDING_2D, tmp, 0);
            int prevTex2d = tmp[0];
            GLES20.glGetIntegerv(GL_TEXTURE_BINDING_EXTERNAL_OES, tmp, 0);
            int prevOes = tmp[0];

            GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, oesTex);
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, fbo);
            GLES20.glViewport(0, 0, width, height);
            GLES20.glDisable(GLES20.GL_SCISSOR_TEST);
            GLES20.glDisable(GLES20.GL_DEPTH_TEST);
            GLES20.glDisable(GLES20.GL_BLEND);
            GLES20.glDisable(GLES20.GL_CULL_FACE);
            GLES20.glColorMask(true, true, true, true);
            GLES30.glBindVertexArray(0);
            GLES20.glBindBuffer(GLES20.GL_ARRAY_BUFFER, 0);

            GLES20.glUseProgram(g.program);
            GLES20.glUniformMatrix4fv(g.uMtx, 1, false, stMatrix, 0);
            GLES20.glUniform1i(g.uTex, 0);
            FloatBuffer quad = g.quad;
            quad.position(0);
            GLES20.glEnableVertexAttribArray(g.aPos);
            GLES20.glEnableVertexAttribArray(g.aUV);
            GLES20.glVertexAttribPointer(g.aPos, 2, GLES20.GL_FLOAT, false, 16, quad);
            quad.position(2);
            GLES20.glVertexAttribPointer(g.aUV, 2, GLES20.GL_FLOAT, false, 16, quad);
            GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4);
            GLES20.glDisableVertexAttribArray(g.aPos);
            GLES20.glDisableVertexAttribArray(g.aUV);
            if (en0) {
                GLES20.glEnableVertexAttribArray(0);
            }
            if (en1) {
                GLES20.glEnableVertexAttribArray(1);
            }

            GLES30.glBindVertexArray(prevVao);
            GLES20.glBindBuffer(GLES20.GL_ARRAY_BUFFER, prevBuf);
            GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, prevOes);
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, prevTex2d);
            GLES20.glActiveTexture(prevActive);
            GLES20.glUseProgram(prevProg);
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, prevFbo);
            GLES20.glViewport(pvx, pvy, pvw, pvh);
            setEnabled(GLES20.GL_SCISSOR_TEST, prevScissor);
            setEnabled(GLES20.GL_DEPTH_TEST, prevDepth);
            setEnabled(GLES20.GL_BLEND, prevBlend);
            setEnabled(GLES20.GL_CULL_FACE, prevCull);
            return true;
        }

        private static void setEnabled(int cap, boolean on) {
            if (on) {
                GLES20.glEnable(cap);
            } else {
                GLES20.glDisable(cap);
            }
        }

        int update() {
            long nowNs = System.nanoTime();
            if (paused) {
                return finished ? 0 : STATUS_PLAYING;
            }
            boolean fresh = false;
            if (!finished) {
                feedInput();
                if (!loopGate.isRestartPending()) {
                    pullOutput(nowNs);
                    presentPending(nowNs);
                }
            }
            if (drainFrame()) {
                fresh = true;
            }
            /* loop: o ultimo quadro do clipe atual (epoch antigo) precisa ser consumido pela
             * SurfaceTexture ANTES de resetar o FrameGate; senao o timestamp dele (~fim do
             * clipe) fica como "ultimo" e todos os quadros do novo loop (timestamp ~0) sao
             * rejeitados para sempre (o clipe congela no quadro final). */
            if (!finished && loopGate.shouldRestart(nowNs)) {
                restartLoop();
            }
            if (!finished && eosPending && (fresh || nowNs - eosPendingNs > 400_000_000L)) {
                eosPending = false;
                finished = true;
            }
            return (fresh ? STATUS_FRESH : 0) | (finished ? 0 : STATUS_PLAYING);
        }

        private void feedInput() {
            if (inputDone || codec == null || extractor == null) {
                return;
            }
            for (int n = 0; n < 4; n++) {
                int inIdx = codec.dequeueInputBuffer(0);
                if (inIdx < 0) {
                    break;
                }
                ByteBuffer ib = codec.getInputBuffer(inIdx);
                if (ib == null) {
                    break;
                }
                int size = extractor.readSampleData(ib, 0);
                if (size < 0) {
                    codec.queueInputBuffer(inIdx, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                    inputDone = true;
                    break;
                }
                long pts = extractor.getSampleTime();
                codec.queueInputBuffer(inIdx, 0, size, pts < 0 ? 0 : pts, 0);
                extractor.advance();
            }
        }

        private void pullOutput(long nowNs) {
            if (pendingIdx >= 0) {
                return;
            }
            int idx = codec.dequeueOutputBuffer(bufferInfo, 0);
            if (idx < 0) {
                /* INFO_TRY_AGAIN_LATER / INFO_OUTPUT_FORMAT_CHANGED / INFO_OUTPUT_BUFFERS_CHANGED: ждём */
                return;
            }
            boolean eos = (bufferInfo.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
            if (bufferInfo.size > 0) {
                pendingIdx = idx;
                pendingPtsUs = Math.max(0L, bufferInfo.presentationTimeUs);
                pendingEos = eos;
                return;
            }
            codec.releaseOutputBuffer(idx, false);
            if (eos) {
                if (loop) {
                    loopGate.requestRestart(nowNs);
                } else {
                    finished = true;
                }
            }
        }

        private void presentPending(long nowNs) {
            if (pendingIdx < 0) {
                return;
            }
            clock.onFirstFrame(nowNs, pendingPtsUs);
            if (!clock.shouldPresent(nowNs, pendingPtsUs)) {
                return;
            }
            int idx = pendingIdx;
            boolean eos = pendingEos;
            pendingIdx = -1;
            pendingEos = false;
            codec.releaseOutputBuffer(idx, true);
            loopGate.onFrameReleased();
            if (eos) {
                if (loop) {
                    loopGate.requestRestart(nowNs);
                } else {
                    eosPending = true;
                    eosPendingNs = nowNs;
                }
            }
        }

        private void restartLoop() {
            if (codec == null || extractor == null) {
                loopGate.onRestart();
                return;
            }
            /* descarta qualquer quadro antigo ainda na SurfaceTexture antes de zerar o gate */
            for (int n = 0; n < 4 && frameAvailable && st != null; n++) {
                frameAvailable = false;
                try {
                    st.updateTexImage();
                } catch (Throwable ignored) {
                    break;
                }
            }
            try {
                extractor.seekTo(0, MediaExtractor.SEEK_TO_CLOSEST_SYNC);
                codec.flush();
            } catch (Throwable t) {
                Log.w(TAG, "video: reinicio do loop falhou", t);
                loopGate.onRestart();
                finished = true;
                return;
            }
            inputDone = false;
            pendingIdx = -1;
            pendingEos = false;
            lastPresentedPtsNs = 0L;
            clock.restart();
            frameGate.restart();
            loopGate.onRestart();
            /* tex2d nao e limpa nem recriada: ate o 1o quadro da nova volta ela mantem o ultimo
             * quadro valido do clipe, entao a emenda do loop nunca mostra quadro vazio/preto. */
        }

        private boolean drainFrame() {
            if (glContextLost) {
                return false;
            }
            if (!frameAvailable || st == null) {
                return false;
            }
            frameAvailable = false;
            int prevActive = 0, prevTex2d = 0, prevOes = 0;
            boolean saved = false;
            try {
                /* updateTexImage/EGL-привязка работают с активным блоком текстур: держим его на 0,
                 * а состояние движка (активный блок, привязки unit 0) сохраняем и возвращаем. */
                GLES20.glGetIntegerv(GLES20.GL_ACTIVE_TEXTURE, tmp, 0);
                prevActive = tmp[0];
                GLES20.glActiveTexture(GLES20.GL_TEXTURE0);
                GLES20.glGetIntegerv(GLES20.GL_TEXTURE_BINDING_2D, tmp, 0);
                prevTex2d = tmp[0];
                GLES20.glGetIntegerv(GL_TEXTURE_BINDING_EXTERNAL_OES, tmp, 0);
                prevOes = tmp[0];
                saved = true;
                st.updateTexImage();
                loopGate.onFrameDrained();
                if (!frameGate.acceptTimestamp(st.getTimestamp())) {
                    restoreBindings(prevOes, prevTex2d, prevActive);
                    return false;
                }
                st.getTransformMatrix(stMatrix);
                if (!blit()) {
                    restoreBindings(prevOes, prevTex2d, prevActive);
                    return false;
                }
                restoreBindings(prevOes, prevTex2d, prevActive);
                hasFrame = true;
                frameCount++;
                return true;
            } catch (Throwable t) {
                if (saved) {
                    restoreBindings(prevOes, prevTex2d, prevActive);
                }
                Log.w(TAG, "video: updateTexImage/blit falhou", t);
                return false;
            }
        }

        private static void restoreBindings(int prevOes, int prevTex2d, int prevActive) {
            GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, prevOes);
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, prevTex2d);
            GLES20.glActiveTexture(prevActive);
        }

        void setPaused(boolean on) {
            if (paused == on) {
                return;
            }
            paused = on;
            long now = System.nanoTime();
            clock.applyPause(on, now);
            if (audio != null) {
                audio.setPaused(on);
            }
        }

        void close() {
            closed = true;
            if (audio != null) {
                retiring.add(audio);
                audio.quit();
                try {
                    audio.join(250);
                } catch (InterruptedException ignored) {
                    Thread.currentThread().interrupt();
                }
                audio = null;
            }
            if (codec != null) {
                try {
                    codec.stop();
                } catch (Throwable ignored) {
                }
                try {
                    codec.release();
                } catch (Throwable ignored) {
                    releaseFailed = true;
                }
                codec = null;
            }
            if (extractor != null) {
                try {
                    extractor.release();
                } catch (Throwable ignored) {
                    releaseFailed = true;
                }
                extractor = null;
            }
            if (surface != null) {
                try {
                    surface.release();
                } catch (Throwable ignored) {
                    releaseFailed = true;
                }
                surface = null;
            }
            if (st != null) {
                try {
                    st.setOnFrameAvailableListener(null);
                } catch (Throwable ignored) {
                }
                try {
                    st.release();
                } catch (Throwable ignored) {
                    releaseFailed = true;
                }
                st = null;
            }
            if (glContextLost) {
                gl = null;
                fbo = 0;
                oesTex = 0;
                tex2d = 0;
            } else {
                /* o programa blit e compartilhado (SharedGl) e vive enquanto o contexto EGL existir */
                if (fbo != 0) {
                    tmp[0] = fbo;
                    GLES20.glDeleteFramebuffers(1, tmp, 0);
                    fbo = 0;
                }
                if (oesTex != 0) {
                    tmp[0] = oesTex;
                    GLES20.glDeleteTextures(1, tmp, 0);
                    oesTex = 0;
                }
                if (tex2d != 0) {   /* 0 = textura destacada para o motor (detachTexture) */
                    tmp[0] = tex2d;
                    GLES20.glDeleteTextures(1, tmp, 0);
                    tex2d = 0;
                }
            }
            gl = null;
        }
    }

    /** Фоновый декодер AAC -> AudioTrack. Никогда не блокирует GL-поток. */
    private static final class AudioLoop extends Thread {
        private final Source source;
        private final boolean loop;
        private final Player player;
        private volatile boolean quit;
        private volatile boolean paused;
        private final Object lock = new Object();

        AudioLoop(Source source, boolean loop, Player player) {
            super("PkVideoAudio");
            this.source = source;
            this.loop = loop;
            this.player = player;
            setDaemon(true);
        }

        void setPaused(boolean on) {
            paused = on;
            synchronized (lock) {
                lock.notifyAll();
            }
        }

        void quit() {
            quit = true;
            setPaused(false);
        }

        private boolean stalled() {
            Player p = player;
            if (p == null) {
                return false;
            }
            long last = p.lastUpdateNs;
            if (last == 0L || p.closed) {
                return false;
            }
            return System.nanoTime() - last > 800_000_000L;
        }

        @Override
        public void run() {
            MediaExtractor ex = null;
            MediaCodec dec = null;
            AudioTrack track = null;
            try {
                ex = new MediaExtractor();
                source.setOn(ex);
                int trackIdx = -1;
                MediaFormat fmt = null;
                for (int i = 0; i < ex.getTrackCount(); i++) {
                    MediaFormat f = ex.getTrackFormat(i);
                    String mime = f.getString(MediaFormat.KEY_MIME);
                    if (mime != null && mime.startsWith("audio/")) {
                        trackIdx = i;
                        fmt = f;
                        break;
                    }
                }
                if (trackIdx < 0 || fmt == null) {
                    return;
                }
                ex.selectTrack(trackIdx);
                String mime = fmt.getString(MediaFormat.KEY_MIME);
                int sampleRate = fmt.containsKey(MediaFormat.KEY_SAMPLE_RATE)
                        ? fmt.getInteger(MediaFormat.KEY_SAMPLE_RATE) : 48000;
                int channels = fmt.containsKey(MediaFormat.KEY_CHANNEL_COUNT)
                        ? fmt.getInteger(MediaFormat.KEY_CHANNEL_COUNT) : 2;
                if (sampleRate <= 0) {
                    sampleRate = 48000;
                }
                if (channels < 1) {
                    channels = 1;
                }
                dec = MediaCodec.createDecoderByType(mime);
                dec.configure(fmt, null, null, 0);
                dec.start();
                int channelMask = channels == 1
                        ? AudioFormat.CHANNEL_OUT_MONO : AudioFormat.CHANNEL_OUT_STEREO;
                int minBuf = AudioTrack.getMinBufferSize(sampleRate, channelMask,
                        AudioFormat.ENCODING_PCM_16BIT);
                if (minBuf <= 0) {
                    minBuf = sampleRate * channels * 2 / 10;
                }
                int bufBytes = Math.max(minBuf, 4096);
                track = new AudioTrack.Builder()
                        .setAudioAttributes(new AudioAttributes.Builder()
                                .setUsage(AudioAttributes.USAGE_MEDIA)
                                .setContentType(AudioAttributes.CONTENT_TYPE_MOVIE)
                                .build())
                        .setAudioFormat(new AudioFormat.Builder()
                                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                .setSampleRate(sampleRate)
                                .setChannelMask(channelMask)
                                .build())
                        .setBufferSizeInBytes(bufBytes)
                        .setTransferMode(AudioTrack.MODE_STREAM)
                        .build();
                track.play();
                MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
                boolean inputDone = false;
                boolean held = false;
                long bytesWritten = 0;
                int bytesPerFrame = 2 * channels;
                while (!quit && !(player != null && player.closed)) {
                    boolean wantPause = paused || stalled();
                    if (wantPause) {
                        if (!held) {
                            try {
                                track.pause();
                            } catch (Throwable ignored) {
                            }
                            held = true;
                        }
                        synchronized (lock) {
                            try {
                                lock.wait(50);
                            } catch (InterruptedException ie) {
                                // перепроверяем условия
                            }
                        }
                        continue;
                    }
                    if (held) {
                        try {
                            track.play();
                        } catch (Throwable ignored) {
                        }
                        held = false;
                    }
                    boolean did = false;
                    if (!inputDone) {
                        int inIdx = dec.dequeueInputBuffer(0);
                        if (inIdx >= 0) {
                            ByteBuffer ib = dec.getInputBuffer(inIdx);
                            int size = ib == null ? -1 : ex.readSampleData(ib, 0);
                            if (size < 0) {
                                dec.queueInputBuffer(inIdx, 0, 0, 0,
                                        MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                                inputDone = true;
                            } else {
                                long pts = ex.getSampleTime();
                                dec.queueInputBuffer(inIdx, 0, size, pts < 0 ? 0 : pts, 0);
                                ex.advance();
                            }
                            did = true;
                        }
                    }
                    int outIdx = dec.dequeueOutputBuffer(info, 0);
                    if (outIdx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                        did = true;
                    } else if (outIdx >= 0) {
                        did = true;
                        boolean eos = (info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
                        ByteBuffer ob = dec.getOutputBuffer(outIdx);
                        if (ob != null && info.size > 0) {
                            ob.position(info.offset);
                            ob.limit(info.offset + info.size);
                            while (ob.remaining() > 0 && !quit && !paused && !stalled()
                                    && !(player != null && player.closed)) {
                                int w = track.write(ob, ob.remaining(),
                                        AudioTrack.WRITE_NON_BLOCKING);
                                if (w < 0) {
                                    break;
                                }
                                if (w == 0) {
                                    try {
                                        Thread.sleep(2);
                                    } catch (InterruptedException ie) {
                                        break;
                                    }
                                } else {
                                    bytesWritten += w;
                                }
                            }
                        }
                        dec.releaseOutputBuffer(outIdx, false);
                        if (eos && !quit) {
                            if (loop) {
                                ex.seekTo(0, MediaExtractor.SEEK_TO_CLOSEST_SYNC);
                                dec.flush();
                                inputDone = false;
                            } else {
                                break;
                            }
                        }
                    }
                    if (!did) {
                        try {
                            Thread.sleep(5);
                        } catch (InterruptedException ie) {
                            // перепроверяем условия
                        }
                    }
                }
                if (!quit && !loop && track != null) {
                    /* даём прозвучать хвосту, уже записанному в AudioTrack (до 1,5 с) */
                    long totalFrames = bytesWritten / Math.max(1, bytesPerFrame);
                    long t0 = System.nanoTime();
                    while (!quit && !paused && !(player != null && player.closed)
                            && System.nanoTime() - t0 < 1_500_000_000L) {
                        long head = track.getPlaybackHeadPosition() & 0xFFFFFFFFL;
                        if (head + 64L >= totalFrames) {
                            break;
                        }
                        try {
                            Thread.sleep(15);
                        } catch (InterruptedException ie) {
                            // перепроверяем условия
                        }
                    }
                }
            } catch (Throwable t) {
                Log.w(TAG, "video: audio falhou (" + source.path + ")", t);
            } finally {
                if (track != null) {
                    try {
                        track.pause();
                    } catch (Throwable ignored) {
                    }
                    try {
                        track.flush();
                    } catch (Throwable ignored) {
                    }
                    try {
                        track.stop();
                    } catch (Throwable ignored) {
                    }
                    try {
                        track.release();
                    } catch (Throwable ignored) {
                        releaseFailed = true;
                    }
                }
                if (dec != null) {
                    try {
                        dec.stop();
                    } catch (Throwable ignored) {
                    }
                    try {
                        dec.release();
                    } catch (Throwable ignored) {
                        releaseFailed = true;
                    }
                }
                if (ex != null) {
                    try {
                        ex.release();
                    } catch (Throwable ignored) {
                        releaseFailed = true;
                    }
                }
            }
        }
    }
}
