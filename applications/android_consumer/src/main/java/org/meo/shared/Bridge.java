package org.meo.shared;

import java.nio.charset.StandardCharsets;

public final class Bridge {
    static { System.loadLibrary("bridge"); }
    private Bridge() {}
    private static native byte[] reportBytes(byte[] input);
    public static String report(String label) {
        byte[] bytes = label == null ? null : label.getBytes(StandardCharsets.UTF_8);
        return new String(reportBytes(bytes), StandardCharsets.UTF_8);
    }
}
