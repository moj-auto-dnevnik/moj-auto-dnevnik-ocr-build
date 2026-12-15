package app.mojautodnevnik.ocrcore;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Proba JNI sloja (racunar: java; Android: app_process). Nije deo aplikacije.
 *   MadOcrJniTest <libonnxruntime.so> <libmadocr.so> <det.ort> <latin.ort> <cyrillic.ort> <slika.madg> <izlaz.txt>
 * Izlaz.txt ima isti oblik kao izlaz programa ocrcli ("red TAB pismo TAB tekst"), pa se poredi istim postupkom.
 */
public final class MadOcrJniTest {
    private static int fails = 0;
    private static void check(String name, boolean ok, String detail) {
        System.out.println("JNI_" + name + "=" + (ok ? "OK" : "NEUSPEH") + (detail == null ? "" : " " + detail));
        if (!ok) fails++;
    }
    private static ByteBuffer direct(String path) throws Exception {
        FileInputStream in = new FileInputStream(path);
        try {
            FileChannel ch = in.getChannel(); ByteBuffer b = ByteBuffer.allocateDirect((int) ch.size());
            while (b.hasRemaining() && ch.read(b) >= 0) { /* citanje do kraja */ }
            b.flip(); return b;
        } finally { in.close(); }
    }
    private static String unescape(String s) {
        StringBuilder o = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c != '\\') { o.append(c); continue; }
            char n = s.charAt(++i);
            if (n == 'u') { o.append((char) Integer.parseInt(s.substring(i + 1, i + 5), 16)); i += 4; } else o.append(n);
        }
        return o.toString();
    }
    public static void main(String[] a) throws Exception {
        if (a.length != 7) { System.out.println("ERROR=upotreba"); System.exit(1); }
        System.load(new File(a[0]).getAbsolutePath());
        System.load(new File(a[1]).getAbsolutePath());
        System.out.println("JNI_VERZIJA=" + MadOcrNative.nativeVersion());
        final ByteBuffer det = direct(a[2]), latin = direct(a[3]), cyr = direct(a[4]);
        ByteBuffer file = direct(a[5]); file.order(ByteOrder.LITTLE_ENDIAN);
        final int w = file.getInt(4), h = file.getInt(8);
        final ByteBuffer pixels = ByteBuffer.allocateDirect(w * h);
        file.position(12); pixels.put(file); pixels.flip();

        // izmenjen model mora biti odbijen izuzetkom, bez prekida procesa
        ByteBuffer bad = ByteBuffer.allocateDirect(latin.capacity());
        bad.put(latin.duplicate()); bad.flip(); bad.put(bad.capacity() / 2, (byte) (bad.get(bad.capacity() / 2) ^ 1));
        String msg = "";
        try { MadOcrNative.nativeCreate(det, bad, cyr, 0); } catch (IllegalStateException e) { msg = e.getMessage(); }
        check("IZMENJEN_MODEL_ODBIJEN", msg.startsWith("MADOCR_MODEL_HASH"), msg);
        msg = "";
        try { MadOcrNative.nativeCreate(det, ByteBuffer.allocate(16), cyr, 0); } catch (IllegalStateException e) { msg = e.getMessage(); }
        check("OBICAN_BAFER_ODBIJEN", msg.startsWith("MADOCR_ARG"), msg);

        final long handle = MadOcrNative.nativeCreate(det, latin, cyr, 0);
        check("UCITAVANJE", handle != 0, null);

        msg = "";
        try { MadOcrNative.nativeRun(handle, pixels, w, h + 1, w, MadOcrNative.PIXEL_GRAY, 0, 0); } catch (IllegalStateException e) { msg = e.getMessage(); }
        check("PREMALI_BAFER_ODBIJEN", msg.startsWith("MADOCR_ARG"), msg);

        long t0 = System.nanoTime();
        byte[] json = MadOcrNative.nativeRun(handle, pixels, w, h, w, MadOcrNative.PIXEL_GRAY, 0, 0);
        String s = new String(json, "UTF-8");
        System.out.println("JNI_OBRADA_MS=" + (System.nanoTime() - t0) / 1000000);
        Matcher m = Pattern.compile("\\{\"text\":\"((?:[^\"\\\\]|\\\\.)*)\",\"x\":[^}]*?\"src\":\"(\\w+)\",\"row\":(\\d+)").matcher(s);
        StringBuilder out = new StringBuilder(); int n = 0;
        while (m.find()) { out.append(m.group(3)).append('\t').append(m.group(2)).append('\t').append(unescape(m.group(1))).append('\n'); n++; }
        FileOutputStream f = new FileOutputStream(a[6]);
        try { f.write(out.toString().getBytes("UTF-8")); } finally { f.close(); }
        check("OBRADA", n > 0, n + " mesta sa tekstom");

        // otkazivanje iz druge niti
        Thread t = new Thread(new Runnable() { public void run() {
            try { Thread.sleep(15); } catch (InterruptedException e) { /* nista */ }
            MadOcrNative.nativeCancel(handle);
        } });
        msg = ""; t.start();
        try { MadOcrNative.nativeRun(handle, pixels, w, h, w, MadOcrNative.PIXEL_GRAY, 0, 0); } catch (IllegalStateException e) { msg = e.getMessage(); }
        t.join();
        check("OTKAZIVANJE", msg.startsWith("MADOCR_CANCELLED"), msg);
        msg = "";
        try { MadOcrNative.nativeRun(handle, pixels, w, h, w, MadOcrNative.PIXEL_GRAY, 0, 1); } catch (IllegalStateException e) { msg = e.getMessage(); }
        check("ISTEK_VREMENA", msg.startsWith("MADOCR_TIMEOUT"), msg);

        // posle otkazivanja i isteka: isti rezultat
        String again = new String(MadOcrNative.nativeRun(handle, pixels, w, h, w, MadOcrNative.PIXEL_GRAY, 0, 0), "UTF-8");
        check("PONOVLJENA_OBRADA_ISTI_REZULTAT", again.equals(s), null);
        MadOcrNative.nativeDestroy(handle);
        System.out.println("JNI_PROBA=" + (fails == 0 ? "OK" : "NEUSPEH"));
        System.exit(fails == 0 ? 0 : 1);
    }
}
