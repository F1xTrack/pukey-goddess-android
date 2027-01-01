package com.nativeruntimetest;

import android.media.MediaExtractor;
import java.io.File;
import java.io.FileDescriptor;
import java.io.IOException;
import java.nio.file.Files;

public final class VideoSourceTest {
    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    public static void main(String[] args) throws IOException {
        File pak = new File(args[0]);
        Files.write(pak.toPath(), new byte[32]);
        try {
            long offset = 12L, length = 20L;
            AndroidVideoPlayer.Source range = new AndroidVideoPlayer.Source(pak.getPath(), offset, length);
            MediaExtractor video = new MediaExtractor(), audio = new MediaExtractor();
            range.setOn(video);
            range.setOn(audio);
            FileDescriptor videoFd = video.fd, audioFd = audio.fd;
            check(videoFd != audioFd && !videoFd.valid() && !audioFd.valid());
            check(video.offset == offset && video.length == length);
            check(audio.offset == offset && audio.length == length);

            MediaExtractor failure = new MediaExtractor();
            failure.fail = true;
            try {
                range.setOn(failure);
                throw new AssertionError("extractor error not propagated");
            } catch (IOException expected) {
                check(failure.fd != null && !failure.fd.valid());
            }
            MediaExtractor outside = new MediaExtractor();
            try {
                new AndroidVideoPlayer.Source(pak.getPath(), Long.MAX_VALUE, length).setOn(outside);
                throw new AssertionError("invalid range accepted");
            } catch (IOException expected) {
                check(outside.fd == null);
            }
            MediaExtractor loose = new MediaExtractor();
            new AndroidVideoPlayer.Source("loose.mp4").setOn(loose);
            check("loose.mp4".equals(loose.path) && loose.fd == null);
        } finally {
            Files.delete(pak.toPath());
        }
        System.out.println("PASS: Java loose/range source, identical A/V bounds, FD closed on success/failure");
    }
}
