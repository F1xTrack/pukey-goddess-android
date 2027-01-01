package android.media;

public final class MediaCodec {
    public static final class BufferInfo {}
    public int stops, releases;
    public boolean fail;
    public void stop() { ++stops; }
    public void release() {
        ++releases;
        if (fail) throw new IllegalStateException();
    }
}
