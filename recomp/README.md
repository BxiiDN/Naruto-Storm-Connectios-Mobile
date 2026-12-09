# Runtime native NarutoStorm CM — static recompilation

Tujuan: menjalankan EXE Windows x86-64 *Storm Connections* milik pengguna secara native di Android ARM64
dengan **static recompilation** — kode mesin x86-64 diterjemahkan sekali (ahead-of-time) menjadi C, lalu
dikompilasi untuk ARM64. **Tidak ada** emulator, JIT, VM, Wine, Box64, FEX, atau streaming.

> **Status: belum bisa menjalankan game.** Yang ada sekarang adalah rekompiler, inti runtime, dan subsistem
> file/mods/save yang sudah diuji pada program uji buatan sendiri. Renderer, input, audio, thread, dan
> eksepsi belum ada (lihat [Hambatan berikutnya](#hambatan-berikutnya)). Launcher tetap menampilkan
> "Runtime game belum terpasang".

## Komponen

| Bagian | Lokasi | Fungsi |
|---|---|---|
| `nscm-recomp` | `tool/` | Membaca PE32+, menemukan fungsi (entry, export, TLS, `.pdata` + fragmen berantai, target `call`, pointer kode dari relokasi/`lea`), memulihkan jump table (gaya clang & MSVC), decode dengan Zydis, menerjemahkan tiap instruksi ke C, menulis laporan cakupan JSON. Instruksi yang belum didukung **tidak ditebak**: menjadi `nscm_unimpl()` dan dihitung di laporan. |
| Inti runtime | `runtime/include/nscm_rt.h`, `runtime/src/rt_core.c` | State register, akses memori, flag x86 (CF/PF/AF/ZF/SF/OF), mul/div 128-bit, string op `rep`, atomik (`lock`, `cmpxchg16b`), SSE–SSE4.1 dengan aturan NaN x86, `cpuid` (melaporkan hanya fitur yang didukung), dispatch alamat guest → fungsi C. |
| Loader | `runtime/src/loader.c` | Memetakan section dari EXE pengguna (tanpa izin eksekusi), relokasi DIR64 bila basis berbeda, IAT → thunk, TLS statis, verifikasi identitas EXE (ukuran + CRC32). |
| Win32 | `runtime/src/win32_kernel32.c` | Implementasi sendiri subset `kernel32` (file, heap, virtual memory, waktu, modul, TLS, konversi teks) di atas POSIX. Fungsi yang belum ada dilaporkan namanya saat dipanggil. |
| VFS | `runtime/src/vfs.c` | `C:\Game\…` / path relatif → folder game (**hanya baca**), dengan **mod di atasnya sesuai urutan muat** (terakhir menang); tulisan ke folder game → `save/gamedir` (copy-on-write); `C:\Users\Player\…` → `save/profile`; selain itu ditolak; pencarian tidak peka huruf seperti Windows. |
| API | `runtime/include/nscm_runtime.h` | `nscm_runtime_run(config)`: path EXE, folder game, folder mod berurutan, folder save, sink konsol/log. |

## Uji yang dijalankan

```bash
recomp/tests/run_tests.sh            # butuh clang, cmake, Android NDK; ARM64 dijalankan via qemu-aarch64 bila ada
```

Program uji Windows dibangun di sini dengan clang + lld-link (tanpa CRT), direkompilasi, lalu dijalankan
di host x86-64 dan ARM64 (biner Android statis). `qemu-aarch64` hanya alat uji di mesin build, bukan bagian runtime.

| Uji | Isi | Pembanding |
|---|---|---|
| `t_core` (O0, O2, O2 tanpa `.pdata`, O2+SSE4.1) | aritmetika 8–64 bit, div, geser/rotasi, switch → jump table, pointer fungsi, rekursi, salinan struct, float/SSE, loop tervektorisasi | build native dari sumber sama |
| `t_core` O2 + `NSCM_FORCE_RELOC=1` | image dipaksa di basis lain → jalur relokasi | sama |
| `t_insn` | ~220 kelompok instruksi via inline-asm (ALU semua lebar + flag terdefinisi, shift/rotate/shld, mul/div, bit ops, setcc/cmovcc 16 kondisi, atomik, string op, SSE/SSSE3/SSE4.1 dengan NaN/inf/−0) | **CPU x86-64 asli** menjalankan asm yang sama |
| `t_files` | mod menimpa file game (urutan muat, beda huruf besar/kecil), save ke profil, copy-on-write, path `..`/drive lain ditolak, heap, info modul, `GetProcAddress` | output yang diharapkan + cek file host (file game asli tetap utuh) |

Hasil terakhir: **14/14 lulus** (x86-64 dan ARM64), cakupan instruksi 100% pada program uji.
Catatan: program uji dibuat clang, bukan MSVC; pola kode game asli akan berbeda dan cakupannya baru
diketahui setelah analisis EXE asli.

## Memakai pada EXE sendiri (di PC/WSL milik pengguna)

```bash
cmake -S recomp -B build-recomp -DCMAKE_BUILD_TYPE=Release && cmake --build build-recomp -j2
./build-recomp/nscm-recomp /path/NSUNSC.exe --analyze-only --report report.json
```

`report.json` hanya berisi statistik (jumlah fungsi/instruksi, instruksi belum didukung per mnemonic,
daftar import per DLL, section) — **tanpa kode game** — dan aman dibagikan untuk perencanaan tahap berikutnya.

Mode penuh (`--out DIR`) menghasilkan C yang merupakan **turunan kode game**: simpan secara pribadi,
jangan di-commit ke repo publik (folder `/private/` dan `/recomp-gen/` sudah di-gitignore).

## Hambatan berikutnya

1. **EXE asli belum dianalisis.** Sesi pengembangan ini tidak punya akses ke tablet atau file game.
   Input yang dibutuhkan: `report.json` dari perintah di atas, atau ekspor Diagnostik launcher setelah
   scan (berisi kartu "Runtime native": import per DLL, `.pdata`, entropi section, indikasi perlindungan).
2. **Perlindungan/DRM.** Bila EXE terenkripsi/terlindungi (SteamStub, Denuvo, VMProtect), kode itu tidak
   bisa direkompilasi statis. Runtime ini **tidak** akan membongkar atau mengakali DRM.
3. **Renderer**: Direct3D 11/DXGI → Vulkan buatan sendiri (termasuk shader DXBC → SPIR-V offline).
   Setelah ada, pengaturan grafis launcher dan driver (adrenotools) dihubungkan ke proses renderer.
4. **Input**: XInput/Win32 input dari kontrol sentuh & gamepad launcher.
5. **Audio/video**: XAudio2/WASAPI → AAudio; middleware audio/video yang terhubung statis ikut direkompilasi.
6. **Thread & sinkronisasi**: `CreateThread`, event/mutex/critical section nyata (saat ini satu thread; critical section no-op).
7. **Eksepsi**: SEH/C++ (`RtlUnwindEx`, `__CxxFrameHandler`), x87, AVX, SSE4.2 (`crc32`, `pcmp*str*`).
8. **Integrasi Android**: JNI bridge + backend VFS untuk Storage Access Framework (folder dipilih pengguna),
   lalu `NativeGameRuntime` di launcher. Baru setelah itu tombol MAIN boleh aktif.
9. **Performa**: register disimpan di struct dan flag dihitung segera; optimasi (register lokal, analisis liveness flag) setelah benar.

## Lisensi pihak ketiga

- Zydis & Zycore (MIT) — `third_party/zydis`, `third_party/zycore` (encoder Zydis dihapus; lihat `third_party/ZYDIS_VENDORED_FROM.txt`).
