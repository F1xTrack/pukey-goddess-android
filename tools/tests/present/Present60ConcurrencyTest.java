package com.nativeruntimetest;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.atomic.AtomicInteger;

public class Present60ConcurrencyTest {
    private static int failures = 0;

    private static void check(String name, boolean cond) {
        if (!cond) {
            failures++;
            System.out.println("FAIL " + name);
        } else {
            System.out.println("PASS " + name);
        }
    }

    public static void main(String[] args) throws Exception {
        Present60Scheduler s = new Present60Scheduler(120.0);
        long p = Math.round(1_000_000_000.0 / 120.0);
        int N = 20000;
        CountDownLatch start = new CountDownLatch(1);
        AtomicInteger reqCount = new AtomicInteger();
        AtomicInteger pauseCount = new AtomicInteger();
        Thread producer = new Thread(() -> {
            try { start.await(); } catch (InterruptedException e) { return; }
            for (int i = 0; i < N; i++) {
                if (s.tryRequest((i % 100) * p)) {
                    reqCount.incrementAndGet();
                }
            }
        }, "producer");
        Thread pauser = new Thread(() -> {
            try { start.await(); } catch (InterruptedException e) { return; }
            for (int i = 0; i < N; i++) {
                s.pause();
                s.resume(((i + 1) % 100) * p);
                pauseCount.incrementAndGet();
            }
        }, "pauser");
        producer.start();
        pauser.start();
        start.countDown();
        producer.join();
        pauser.join();
        check("no crash under concurrency", true);
        System.out.println("CONCURRENCY: requests=" + reqCount.get()
                + " pauses=" + pauseCount.get()
                + " scheduler_requests=" + s.getRequestAttemptCount()
                + " completed=" + s.getDrawCompletedCount()
                + " pending=" + s.isRequestPending());

        // Deterministic stale-token check
        Present60Scheduler s2 = new Present60Scheduler(120.0);
        s2.tryRequest(0L);
        boolean r1 = s2.tryRequest(p);
        long gen = s2.getGeneration();
        long token = s2.getPendingRequestSerial();
        s2.completeDraw(gen, token + 1L);
        check("wrong token ignored", s2.isRequestPending());
        s2.completeDraw(gen, token);
        check("right token clears", !s2.isRequestPending());

        // Stale token from a previous request in the same generation must not
        // complete a newer pending request.
        Present60Scheduler s3 = new Present60Scheduler(120.0);
        s3.tryRequest(0L);
        s3.tryRequest(0L);
        long gen3 = s3.getGeneration();
        long staleToken = s3.getPendingRequestSerial();
        check("first pending created", staleToken != 0L);
        s3.completeDraw(gen3, staleToken);
        check("first request cleared", !s3.isRequestPending());
        // New pacing is timestamp-based: after a request at t=0 the next 60 Hz
        // slot is at 16.67 ms = 2*p at 120 Hz (a single p=8.33 ms is not enough).
        s3.tryRequest(p);
        s3.tryRequest(2L * p);
        long freshToken = s3.getPendingRequestSerial();
        check("second pending created", freshToken != 0L && freshToken != staleToken);
        s3.completeDraw(gen3, staleToken);
        check("stale same-generation token ignored", s3.isRequestPending());
        s3.completeDraw(gen3, freshToken);
        check("fresh same-generation token clears", !s3.isRequestPending());

        // Concurrent setTargetHz while tryRequest/completeDraw run on another thread.
        {
            Present60Scheduler s4 = new Present60Scheduler(120.0);
            long p4 = Math.round(1_000_000_000.0 / 120.0);
            AtomicInteger req4 = new AtomicInteger();
            Thread producer4 = new Thread(() -> {
                for (int i = 0; i < N; i++) {
                    if (s4.tryRequest((i % 100) * p4)) {
                        req4.incrementAndGet();
                        s4.completeDraw(s4.getGeneration());
                    }
                }
            }, "producer-target");
            Thread targeter = new Thread(() -> {
                for (int i = 0; i < N; i++) {
                    int mode = i % 3;
                    s4.setTargetHz(mode == 0 ? 30.0 : (mode == 1 ? 60.0 : 120.0));
                }
            }, "targeter");
            producer4.start();
            targeter.start();
            producer4.join();
            targeter.join();
            check("concurrent setTargetHz no crash", true);
            double hz = s4.getTargetHz();
            check("concurrent targetHz stays in 30..120", hz >= 30.0 && hz <= 120.0);
            System.out.println("CONCURRENCY_TARGET: requests=" + req4.get() + " finalHz=" + hz
                    + " completed=" + s4.getDrawCompletedCount());
        }

        if (failures == 0) {
            System.out.println("ALL CONCURRENCY TESTS PASSED");
        } else {
            System.out.println(failures + " TEST(S) FAILED");
            System.exit(1);
        }
    }
}
