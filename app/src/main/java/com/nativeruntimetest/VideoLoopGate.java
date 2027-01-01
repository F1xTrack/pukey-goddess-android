package com.nativeruntimetest;

/**
 * Production helper for the EOS -> loop-restart handshake of AndroidVideoPlayer.
 * Pure Java (no Android imports) so it is host-testable.
 *
 * A looping clip reaches EOS on the last output buffer. That buffer is released to the
 * Surface with render=true, so its onFrameAvailable callback arrives asynchronously.
 * Restarting the codec (seekTo + flush) in the same call stack used to reset the
 * FrameGate *before* that last frame of the old epoch was drained: the old-epoch frame
 * (timestamp ~ end of clip) was then accepted as the first frame of the new epoch and
 * every new-epoch frame (timestamps restarting near 0) was rejected as "older" forever.
 *
 * This gate defers the restart until every rendered frame of the current epoch has been
 * consumed by updateTexImage() (or a short timeout expires if a callback never arrives).
 */
public final class VideoLoopGate {
    /** Fallback if the SurfaceTexture callback for the EOS frame never arrives. */
    public static final long DRAIN_TIMEOUT_NS = 100_000_000L;

    private boolean restartPending;
    private long pendingSinceNs;
    private long framesReleased;
    private long framesDrained;

    /** A frame was rendered to the SurfaceTexture (releaseOutputBuffer(..., true)). */
    public void onFrameReleased() {
        framesReleased++;
    }

    /** A frame was consumed by SurfaceTexture.updateTexImage() (accepted or not by the gate). */
    public void onFrameDrained() {
        framesDrained++;
    }

    /** EOS reached for a looping clip: schedule the codec restart for a later update. */
    public void requestRestart(long nowNs) {
        if (!restartPending) {
            restartPending = true;
            pendingSinceNs = nowNs;
        }
    }

    public boolean isRestartPending() {
        return restartPending;
    }

    /**
     * true when every frame released in the current epoch has been drained by the
     * SurfaceTexture consumer, or when the drain wait exceeded {@link #DRAIN_TIMEOUT_NS}.
     */
    public boolean shouldRestart(long nowNs) {
        if (!restartPending) {
            return false;
        }
        return framesDrained >= framesReleased || nowNs - pendingSinceNs >= DRAIN_TIMEOUT_NS;
    }

    /** Restart performed: start a new epoch with empty frame counters. */
    public void onRestart() {
        restartPending = false;
        pendingSinceNs = 0L;
        framesReleased = 0L;
        framesDrained = 0L;
    }

    public long getFramesReleased() {
        return framesReleased;
    }

    public long getFramesDrained() {
        return framesDrained;
    }
}
