# NarutoStorm CM

Launcher Android untuk **NS Connections Mobile** di **Xiaomi Pad 6** (pipa · Snapdragon 870 · Adreno 650).

> **Ini hanya launcher.** Tidak ada port game, recompilation, emulator, atau runtime game di repo ini.
> Tombol **MAIN** menampilkan *"Runtime game belum terpasang"* sampai runtime native dipasang
> lewat antarmuka yang sudah disiapkan (lihat [Integrasi runtime](#integrasi-runtime)).

- Kotlin + Jetpack Compose, satu Activity, landscape 16:10, tema biru-hitam/oranye/cyan.
- NDK hanya untuk uji grafis Vulkan sintetis (libadrenotools, proses terpisah, tanpa root).
- 100% offline: tanpa izin INTERNET, akun, iklan, langganan, atau root.
- minSdk 29 · target/compile SDK 35 · ABI arm64-v8a.

## Status fitur

### Berfungsi sekarang (tahap launcher)

| Area | Yang berfungsi |
|---|---|
| Beranda | Artwork, nama game, versi terdeteksi, status file, profil aktif, tombol MAIN (jujur: runtime belum terpasang) |
| Folder game | Pemilih folder Android (SAF) ke `/storage/emulated/0/NSConnection`, izin persisten, scan rekursif otomatis, scan ulang, progres, batal, inventaris file; deteksi izin dicabut / folder dipindah. **Hanya baca**: file game tidak pernah diubah/dihapus |
| Deteksi versi | Parser PE + `VS_VERSIONINFO` (bukan sekadar nama EXE). File `.exe` yang bukan PE valid tidak dihitung |
| Grafis | Resolusi internal, render scale, rasio (asli/16:9/16:10), batas FPS, VSync, frame pacing, tekstur, AA, AF, bayangan, bloom, motion blur, efek; preset Hemat/Seimbang/Kualitas/Kustom; tersimpan & dapat dipulihkan. Semua opsi berlabel **"Menunggu runtime"** |
| Kontrol sentuh | Editor: stik analog, D-pad, tombol aksi, shoulder, menu; pindah, ubah ukuran, opasitas, label, deadzone, sensitivitas; banyak profil, reset, impor/ekspor JSON. Pemetaan Storm Connections ditandai **perlu verifikasi** |
| Simulasi input | Multitouch, kombinasi tombol, stik analog — tanpa game, ada mode layar penuh |
| Gamepad | Deteksi USB/Bluetooth via `InputManager`, uji tombol/trigger/analog langsung, remap & profil per controller, deadzone, invert Y |
| Bluetooth | Izin `BLUETOOTH_SCAN/CONNECT`, pencarian & pairing lewat API Android. Perangkat **tidak** dianggap gamepad sampai Android melaporkannya sebagai input gamepad |
| Save | Profil, impor file/ZIP, ekspor, backup & restore di direktori milik launcher; backup otomatis sebelum setiap penggantian/hapus/restore; format ditandai **"Belum diverifikasi"**, tanpa konversi |
| Mods | Impor ZIP, metadata (`mod.json`), daftar file, aktif/nonaktif, urutan muat, cek konflik path; disimpan terpisah dari data game; DLL/EXE tidak pernah dijalankan |
| Driver | Driver sistem + impor paket Turnip (format adrenotools): validasi `meta.json`, ELF ARM64, versi Android minimum, kelengkapan & dependensi |
| Uji grafis sintetis | Scene Vulkan di proses `:drivertest` (crash tidak menjatuhkan launcher): versi driver, fitur, waktu GPU/submit, frame-time ke layar, pemeriksaan piksel, error. Dilabeli **sintetis**; tidak ada klaim "driver terbaik" |
| Diagnostik | Info aplikasi & perangkat, status, ekspor ZIP (scan, uji driver, uji input, konfigurasi, launch config, log) |
| Ketahanan | Tulis atomik, file konfigurasi rusak → `*.corrupt` + nilai bawaan, cek ruang kosong, zip-slip & CRC, staging + swap folder, scan di scope aplikasi |

### Menunggu runtime game (belum ada)

- Menjalankan game dan seluruh gameplay.
- Penerapan pengaturan grafis, layout kontrol, profil gamepad, mods, dan driver ke game.
- Verifikasi format save PC dan pemetaan tombol Storm Connections.
- Penonaktifan otomatis opsi yang tidak didukung (sistem kemampuan sudah ada: `CapabilityGate`).
- Penilaian driver untuk Storm Connections (butuh uji game sungguhan).

### Jalur native (riset, belum runtime)

[`tools/native_poc`](tools/native_poc/README.md) berisi kode mesin x86-64 nyata dari `NSUNSC.exe` yang direkompilasi statis ke C lalu ke ARM64, dan dijalankan di Pad 6 tanpa emulator. Hasilnya identik bit per bit dengan byte x86 asli. Bukti yang sudah ada:

- **RNG dan hash Nucc** (6 fungsi): 3.069.737 keluaran uji, termasuk kasus batas, tanpa satu pun selisih dengan oracle.
- **Pipeline arsip aset** (dekripsi Nucc dan dekompresi CRILAYLA, 7 fungsi): semua 4.012 entri terkompresi di `dataRegion.cpk` dan `platform1.cpk` diproses, menghasilkan 2,61 GB keluaran.

Ini bukan gameplay. README tersebut juga memuat peta hambatan menuju inisialisasi game, diukur dari kode: cakupan lifter 49% per fungsi, 643 call tidak langsung di jalur `WinMain`, serta grafis, audio, dan I/O yang hanya dapat dijangkau lewat dispatch tidak langsung. Milestone berikutnya juga tercantum di sana.

## Build

Prasyarat: JDK 17+, Android SDK (platform 35, build-tools 35.0.0), NDK 27.2.12479018, CMake 3.22.1.

```bash
./gradlew assembleDebug
```

```bash
./gradlew testDebugUnitTest lintDebug assembleRelease
```

Output:

- `app/build/outputs/apk/debug/app-debug.apk`
- `app/build/outputs/apk/release/app-release.apk` (R8, ~3 MB)

`gradle.properties` membatasi memori & paralelisme untuk laptop RAM 8 GB
(`-Xmx2g`, `workers.max=2`, `parallel=false`). Naikkan bila RAM lebih besar.

### Artwork (tidak ada di repo)

Repo ini publik, sedangkan artwork resmi game milik pemegang hak ciptanya, jadi tidak di-commit.
Taruh artwork Anda di `branding/artwork.webp`, lalu:

```bash
./tools/make_branding.sh
```

Tanpa artwork, build memakai ikon/hero pengganti milik proyek (`app/src/placeholder/res`).

### Signing

Debug dan release ditandatangani `app/keystore/nscm-dev.jks` (kunci pengembangan, sengaja di repo)
agar update via `adb install -r` tidak menghapus data. Untuk distribusi, buat `keystore.properties`
di root (`storeFile`, `storePassword`, `keyAlias`, `keyPassword`); file ini di-gitignore dan otomatis dipakai.

## Pasang di Pad 6 (ADB)

Aktifkan *USB debugging*, lalu:

```bash
adb install -r app/build/outputs/apk/release/app-release.apk
```

`-r` mempertahankan data aplikasi lama. **Jangan** `adb uninstall` atau `pm clear` bila ingin menjaga data.

## Pengujian

```bash
./gradlew testDebugUnitTest
```

58 tes JVM, termasuk:

- Parser PE dengan EXE asli (dibuat dengan `llvm-rc` + `lld-link`), validator ELF/driver dengan `.so` ARM64/ARM32 asli (simbol HAL `HMI`, seperti driver Turnip nyata).
- Aturan mods, matematika input & simulator multitouch, preset grafis & `CapabilityGate`, ZIP (zip-slip, CRC rusak), `JsonStore` pulih dari file rusak, impor/ekspor layout.
- Robolectric: alur nyata save (backup sebelum ganti, restore), mods (konflik, DLL diblokir), driver (impor/tolak/hapus, validasi ulang driver lama).
- Robolectric (grafis native): semua layar dirender di 1280×800 dp tanpa crash. Set `NSCM_SCREENS=/path` untuk menyimpan tangkapan layar.

Inti uji Vulkan (`vk_test_core.cpp`) juga diuji di host dengan lavapipe + ASan/UBSan:

```bash
./tools/host_vktest/build_and_run.sh
```

## Integrasi runtime

Kontrak v1 (`RuntimeRegistry.SUPPORTED_ABI = 1`):

1. Sediakan kelas `com.narutostorm.cm.runtime.impl.NativeGameRuntime(context: Context)` yang mengimplementasikan
   `com.narutostorm.cm.runtime.GameRuntime` (`info`, `checkGame`, `launch`).
2. `RuntimeInfo.capabilities` menentukan opsi mana yang aktif; sisanya otomatis dinonaktifkan di UI.
3. Launcher menyerahkan `LaunchConfig` (juga ditulis ke `files/runtime/launch_config.json`): URI folder game,
   versi terdeteksi, pengaturan grafis, file layout & profil controller, direktori save profil aktif,
   mods aktif sesuai urutan, dan driver (folder + nama library untuk adrenotools).
4. Sisi native didokumentasikan di `app/src/main/cpp/runtime_api/nscm_runtime_api.h`.

## Struktur

```
app/src/main/java/com/narutostorm/cm/
  core/        penyimpanan atomik, ZIP aman, log, path
  game/        folder SAF, scan, parser PE
  graphics/    pengaturan & preset
  controls/    model layout, simulator, matematika input
  gamepad/     deteksi, remap, Bluetooth
  saves/ mods/ driver/ diagnostics/ runtime/
  ui/          Compose (tema, komponen, layar)
app/src/main/cpp/    uji Vulkan sintetis (JNI) + kontrak runtime
third_party/libadrenotools/   BSD-2-Clause, tanpa modifikasi
tools/               branding, uji host Vulkan
```

## Lisensi pihak ketiga

- [libadrenotools](https://github.com/bylaws/libadrenotools) — BSD 2-Clause (`third_party/libadrenotools/LICENSE`).
- AndroidX/Jetpack Compose, Kotlin, kotlinx — Apache 2.0.

## Hasil uji perangkat

Lihat [docs/PENGUJIAN-PAD6.md](docs/PENGUJIAN-PAD6.md): hasil per area di Pad 6, hash APK yang diuji, bug yang diperbaiki.
Controller fisik belum diuji.
