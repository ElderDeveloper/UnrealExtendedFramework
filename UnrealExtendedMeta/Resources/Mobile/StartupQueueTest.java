// Copyright Moon Punch Games. All Rights Reserved.
package com.moonpunch.extendedmeta;

/** Exercises the production nested class without loading Android handlers, JNI or any network services. */
public final class StartupQueueTest {
    public static void main(String[] args) {
        MetaMobile.StartupQueue queue = new MetaMobile.StartupQueue();
        StringBuilder log = new StringBuilder();
        long first = queue.enqueue(1, () -> log.append("stale"));
        check(first > 0);
        check(queue.enqueue(2, () -> log.append(queue.ready() ? "unexpected" : "timeout")) == 0);
        queue.cancel(1);
        queue.resolve(first, false);
        check(log.toString().equals("timeout") && !queue.ready());
        long retry = queue.enqueue(3, () -> log.append("-ready"));
        check(retry > first);
        queue.resolve(first, true);
        check(log.toString().equals("timeout") && !queue.ready());
        check(queue.enqueue(4, () -> log.append("-next")) == 0);
        check(queue.enqueue(4, () -> log.append("-duplicate")) == -1);
        queue.resolve(retry, true);
        queue.resolve(retry, false);
        check(queue.ready() && log.toString().equals("timeout-ready-next"));
        check(queue.enqueue(5, () -> log.append("-immediate")) == 0);
        check(log.toString().endsWith("-immediate"));
        MetaMobile.StartupQueue full = new MetaMobile.StartupQueue();
        for (int i = 0; i < 128; i++) check(full.enqueue(i, () -> {}) >= 0);
        check(full.enqueue(128, () -> {}) == -1);
        full.cancel(42);
        check(full.enqueue(129, () -> {}) == 0);
        System.out.println("Android startup queue timeout, retry, bounded admission, cancellation and stale callback checks passed");
    }
    private static void check(boolean ok) { if (!ok) throw new AssertionError(); }
}
