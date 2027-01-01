package android.media;

import java.io.FileDescriptor;
import java.io.IOException;

public final class MediaExtractor {
    public String path;
    public FileDescriptor fd;
    public long offset, length;
    public boolean fail;

    public void setDataSource(String path) {
        this.path = path;
    }

    public void setDataSource(FileDescriptor fd, long offset, long length) throws IOException {
        if (!fd.valid()) throw new AssertionError("invalid FD at setDataSource");
        this.fd = fd;
        this.offset = offset;
        this.length = length;
        if (fail) throw new IOException("synthetic extractor failure");
    }
}
