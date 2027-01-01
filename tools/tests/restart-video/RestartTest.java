package com.nativeruntimetest;

import android.media.MediaCodec;
import android.media.MediaExtractor;
import java.util.concurrent.TimeUnit;

public final class RestartTest {
    private static final Class<?> player = AndroidVideoPlayer.class;

    private static Object install(MediaCodec codec) throws Exception {
        var type = Class.forName(player.getName() + "$Player");
        var ctor = type.getDeclaredConstructor(boolean.class);
        ctor.setAccessible(true);
        Object p = ctor.newInstance(false);
        type.getDeclaredField("codec").set(p, codec);
        var current = player.getDeclaredField("sPlayer");
        current.setAccessible(true);
        current.set(null, p);
        return p;
    }

    public static void main(String[] args) throws Exception {
        MediaCodec first = new MediaCodec();
        Object p = install(first);
        var ctor = Class.forName(player.getName() + "$AudioLoop")
                .getDeclaredConstructor(String.class, boolean.class, p.getClass());
        ctor.setAccessible(true);
        Thread audio = (Thread) ctor.newInstance("fake", false, p);
        p.getClass().getDeclaredField("audio").set(p, audio);
        audio.start();
        assert MediaExtractor.releasing.await(2, TimeUnit.SECONDS);
        AndroidVideoPlayer.close();
        assert first.stops == 1 && first.releases == 1 && audio.isAlive();
        MediaCodec second = new MediaCodec();
        install(second);
        assert !AndroidVideoPlayer.shutdown();
        assert second.stops == 1 && second.releases == 1;
        assert !AndroidVideoPlayer.shutdown();
        MediaExtractor.resume.countDown();
        audio.join(2000);
        assert !audio.isAlive() && AndroidVideoPlayer.shutdown() && AndroidVideoPlayer.shutdown();
        assert second.releases == 1;
        MediaCodec broken = new MediaCodec();
        broken.fail = true;
        install(broken);
        AndroidVideoPlayer.close();
        assert !AndroidVideoPlayer.shutdown() && !AndroidVideoPlayer.shutdown();
        System.out.println("AudioLoop pending -> stopped; codec released once; release failure blocks restart");
    }
}
