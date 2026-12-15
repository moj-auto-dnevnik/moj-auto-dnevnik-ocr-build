package app.mojautodnevnik.ocrcore;

import java.nio.ByteBuffer;

/** Java strana JNI sloja (izdvojena proba, nije deo aplikacije). Biblioteke ucitava pozivalac. */
public final class MadOcrNative {
    private MadOcrNative() {}
    public static final int PIXEL_RGBA = 0, PIXEL_BGRA = 1, PIXEL_GRAY = 2, PIXEL_RGB = 3;
    /** Modeli kao direktni ByteBuffer-i; baca IllegalStateException("MADOCR_MODEL_HASH: ...") za izmenjen model. */
    public static native long nativeCreate(ByteBuffer det, ByteBuffer latin, ByteBuffer cyrillic, int threads);
    /** Vraca JSON (UTF-8). Greska, istek vremena i otkazivanje stizu kao IllegalStateException("MADOCR_<KOD>: ..."). */
    public static native byte[] nativeRun(long handle, ByteBuffer pixels, int width, int height, int stride, int format, int maxSide, int timeoutMs);
    /** Bezbedno iz druge niti. */
    public static native void nativeCancel(long handle);
    public static native void nativeDestroy(long handle);
    public static native String nativeVersion();
}
