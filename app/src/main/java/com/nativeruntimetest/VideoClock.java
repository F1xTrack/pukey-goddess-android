package com.nativeruntimetest;

/**
 * Production helper for MediaCodec PTS timing used by AndroidVideoPlayer.
 * Pure Java (no Android imports) so it is host-testable.
 */
public final class VideoClock {
    private long startTimeNs;
    private long pauseStartNs;
    private boolean started;

    public void reset() {
        startTimeNs = 0L;
        pauseStartNs = 0L;
        started = false;
    }

    public boolean hasStarted() {
        return started;
    }

    public long getStartTimeNs() {
        return startTimeNs;
    }

    public void onFirstFrame(long nowNs, long ptsUs) {
        if (started) {
            return;
        }
        long pts = ptsUs < 0L ? 0L : ptsUs;
        startTimeNs = nowNs - pts * 1000L;
        started = true;
        pauseStartNs = 0L;
    }

    public long dueNs(long ptsUs) {
        long pts = ptsUs < 0L ? 0L : ptsUs;
        if (!started) {
            return Long.MIN_VALUE;
        }
        return startTimeNs + pts * 1000L;
    }

    public boolean shouldPresent(long nowNs, long ptsUs) {
        if (!started) {
            return true;
        }
        long due = dueNs(ptsUs);
        return !(nowNs + 2_000_000L < due);
    }

    public void applyPause(boolean on, long nowNs) {
        if (!started) {
            pauseStartNs = 0L;
            return;
        }
        if (on) {
            pauseStartNs = nowNs;
        } else if (pauseStartNs != 0L) {
            startTimeNs += nowNs - pauseStartNs;
            pauseStartNs = 0L;
        }
    }

    public void restart() {
        reset();
    }

    /**
     * Production helper for rejecting stale SurfaceTexture callbacks after a
     * seek/restart or a clip change. Timestamps are presentation times in
     * nanoseconds (0 means "unknown", which is accepted).
     */
    /**
     * Pure resolver used by AndroidVideoPlayer.resolvePath. Keeps relative
     * resolution under the provided roots and rejects traversal outside them.
     */
    public static String resolvePath(String dataRootDir, String[] candidateBaseDirs, String requestedPath) {
        if (requestedPath == null || requestedPath.isEmpty()) {
            return null;
        }
        java.io.File direct = new java.io.File(requestedPath);
        if (direct.isAbsolute() && direct.isFile()) {
            return direct.getAbsolutePath();
        }
        String key = requestedPath;
        final String prefix = "ux0:data/pukey/";
        if (key.startsWith(prefix)) {
            key = key.substring(prefix.length());
        } else if (key.startsWith("ux0:")) {
            key = key.substring(4);
        }
        while (key.startsWith("./")) {
            key = key.substring(2);
        }
        while (key.startsWith("/")) {
            key = key.substring(1);
        }
        if (key.isEmpty()) {
            return null;
        }
        String[] parts = key.replace('\\', '/').split("/");
        for (String part : parts) {
            if (part.equals("..") || part.equals(".") || part.isEmpty()) {
                // "." segments are harmless but normalised away; ".." escapes root.
                if (part.equals("..")) {
                    return null;
                }
            }
        }
        if (dataRootDir != null && !dataRootDir.isEmpty()) {
            java.io.File c = new java.io.File(new java.io.File(dataRootDir), key);
            if (c.isFile()) {
                return c.getAbsolutePath();
            }
        }
        if (candidateBaseDirs != null) {
            for (String base : candidateBaseDirs) {
                if (base == null || base.isEmpty()) {
                    continue;
                }
                java.io.File c = new java.io.File(new java.io.File(base), key);
                if (c.isFile()) {
                    return c.getAbsolutePath();
                }
            }
        }
        return null;
    }

    public static final class FrameGate {
        private long lastTimestampNs;
        private int epoch;

        public int getEpoch() {
            return epoch;
        }

        public void restart() {
            epoch++;
            lastTimestampNs = 0L;
        }

        public boolean acceptTimestamp(long timestampNs) {
            if (timestampNs == 0L) {
                lastTimestampNs = 0L;
                return true;
            }
            if (lastTimestampNs != 0L && timestampNs < lastTimestampNs) {
                return false;
            }
            lastTimestampNs = timestampNs;
            return true;
        }
    }
}
