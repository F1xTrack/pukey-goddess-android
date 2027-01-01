package com.nativeruntimetest;

public final class QuitTest {
    private static void check(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }

    public static void main(String[] args) throws InterruptedException {
        NativeEngine.QuitGate gate = new NativeEngine.QuitGate(17L);
        int[] calls = {0};
        Runnable cleanup = () -> {
            check(gate.started() && !gate.complete(), "finish raced cleanup");
            calls[0]++;
        };
        check(!gate.started(), "premature stop");
        Thread other = new Thread(() -> gate.close(17L, cleanup));
        other.start();
        other.join();
        check(!gate.started() && calls[0] == 0, "foreign thread");
        check(!gate.close(0L, cleanup), "no current context");
        check(!gate.close(18L, cleanup), "replacement context");
        check(!new NativeEngine.QuitGate(0L).close(0L, cleanup), "no owner");
        check(!gate.started() && calls[0] == 0, "invalid cleanup");
        check(gate.close(17L, cleanup), "owner rejected");
        check(gate.complete() && !gate.close(17L, cleanup), "duplicate stop");
        check(calls[0] == 1, "wrong call count");
        NativeEngine.QuitGate failed = new NativeEngine.QuitGate(21L);
        try {
            failed.close(21L, () -> { throw new IllegalStateException("test"); });
            throw new AssertionError("exception swallowed");
        } catch (IllegalStateException expected) {
            check(failed.started() && !failed.complete(), "failed cleanup published");
            check(!failed.close(21L, cleanup), "retried partial cleanup");
        }
        System.out.println("QuitGate: invalid owners rejected; shutdown once; failure not published");
    }
}
