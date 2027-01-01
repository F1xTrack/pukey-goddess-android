package android.media;

import java.util.concurrent.CountDownLatch;

public final class MediaExtractor {
    public static final CountDownLatch releasing = new CountDownLatch(1);
    public static final CountDownLatch resume = new CountDownLatch(1);
    public void setDataSource(String path) {}
    public int getTrackCount() { return 0; }
    public void release() {
        releasing.countDown();
        try {
            resume.await();
        } catch (InterruptedException e) {
            throw new AssertionError(e);
        }
    }
}
