// Proses ART (app_process): memuat library JNI yang sama lalu menjalankan uji reservasi.
public class NscmReserve {
    static native String run();
    public static void main(String[] a) {
        System.load(a[0]);
        System.out.print(run());
    }
}
