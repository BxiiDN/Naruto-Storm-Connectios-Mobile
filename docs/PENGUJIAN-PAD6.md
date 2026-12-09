# Hasil pengujian di Xiaomi Pad 6

Tanggal: 09 Des 2026. Perangkat: Xiaomi Pad 6 (`pipa`, model 23043RP34C), Android 17 (SDK 37),
Snapdragon 870 / Adreno 650, arm64-v8a. Koneksi ADB dari Windows (`adb.exe`, WSL tidak melihat perangkat USB).

## APK yang diuji

| APK | SHA-256 | Catatan |
|---|---|---|
| `NarutoStormCM-0.1.0-launcher-release.apk` (awal) | `c00b031dc0595c828c95761e34a11c863391e091da3d8356588b2f2a0a8df01d` | Disediakan pengguna (0.1.0-launcher, kunci dev yang sama); menghasilkan temuan di bawah |
| `NarutoStormCM-0.1.0-launcher-fix1.apk` (perbaikan) | `b9cbafefe5a3ef82705f09fe8a71100d4780059f989cbfd23e7b5ca783d5fb1d` | Release R8, ditandatangani kunci dev repo (SHA-256 sertifikat `9df8b2d8…f737c3`) |

Keduanya dipasang dengan `adb install -r` tanpa uninstall atau `pm clear`. Data aplikasi (folder, scan, pengaturan,
save, mods, driver) tetap ada setelah update.

## Hasil per area

| Area | Hasil | Cara uji |
|---|---|---|
| Pemilihan folder `/storage/emulated/0/NSConnection` | Lolos | Pemilih SAF terbuka langsung di NSConnection; izin URI persisten (`persisted=0x1`) |
| Scan | Lolos | 1451 file, 30,2 GB, `status=FILES_FOUND`; versi PE terbaca 1.0.0.0 (sesuai VS_VERSIONINFO exe) |
| Penyimpanan pengaturan | Lolos | Preset Kualitas + rasio 16:10 tetap setelah `am force-stop` dan buka ulang |
| Multitouch | Lolos | Layar sentuh virtual `uinput` (bukan jari): 3 pointer bersamaan, stik x=+1.00, kombinasi A+B, rilis bersih |
| Gamepad | Lolos (virtual) | Gamepad `uinput` VID:PID 045E:028E: hot-plug terdeteksi, stik kiri (+1.00, −0.49), RT 100 %, tombol A/B |
| Controller fisik | **Belum diuji** | Tidak ada controller USB/Bluetooth yang terhubung |
| Save | Lolos | ZIP berisi salinan save Steam asli (`STORMC.S`, `UserInfo`, `CheckBattleCut`): impor, impor ulang → backup otomatis, ekspor → SHA-256 ketiga file identik, hapus → backup otomatis, restore → `UserInfo` kembali dengan SHA-256 sama |
| Mods | Lolos | Dua mod uji: konflik `data/shared/conflict.bin` terdeteksi, pemenang berubah sesuai urutan, `.dll` diblokir, konfigurasi bertahan setelah restart |
| Driver bawaan | Lulus | Adreno 650, Vulkan 1.1.128, driver 0.530.0; piksel sesuai; 144 fps vsync; **BC: tidak** |
| Turnip 24.1.0 R18 (a6xx) | Lulus | Vulkan 1.3.280, Mesa 24.1.0-devel; BC: ya; 121 ekstensi |
| Turnip 24.3.0 R3 | Lulus | Vulkan 1.3.292; BC: ya; 127 ekstensi |
| Turnip 26.0.0 R8 | Lulus | Vulkan 1.3.335 (paket menyebut 1.4.335); BC: ya; 157 ekstensi |

Uji driver adalah scene sintetis di proses `:drivertest`, bukan performa Storm Connections.

## Bug yang ditemukan dari log perangkat dan diperbaiki

1. **Peringatan driver palsu.** Validator mencari simbol `HAL_MODULE_INFO_SYM`, padahal di `<hardware/hardware.h>`
   itu makro untuk simbol `HMI` (yang diekspor ketiga driver Turnip, terbukti dengan `readelf`). Peringatan
   `vk_icdGetInstanceProcAddr` juga keliru karena adrenotools memuat driver lewat jalur HAL. Fixture uji dibuat
   ulang dengan NDK agar mengekspor `HMI`, dan driver yang sudah terpasang divalidasi ulang otomatis
   (`DriverPackageValidator.VERSION = 2`). Di perangkat: 0 peringatan setelah update; log `NSCM/Driver: Validasi ulang` ×3.
2. **Ekspor masuk ke folder game.** DocumentsUI membuka lokasi terakhir (NSConnection), sehingga ZIP ekspor save
   tersimpan di samping file game. Sekarang semua dialog ekspor dibuka di Download (`CreateDocumentInDownloads`).
   File yang sempat tertulis dipindahkan ke Download.

## Temuan yang tidak diubah

- `NSConnection/steam_api.dll` (SHA-256 `eaeaf26f60229ae4d1a9aae07d03ab4e93ea599dd883eb810d6adebcf0e52e14`) tidak ada
  di instalasi Steam PC. File ini DLL x86 32-bit dengan 1.196 ekspor dan string `steam_settings`/`steam_appid.txt`
  (ciri pengganti Steam API). Exe 64-bit mengimpor `steam_api64.dll`, sehingga file ini tidak dimuat. Tidak dihapus.
- Data uji tetap ada: `Download/nscm_save_test.zip`, `nscm_mod_A.zip`, `nscm_mod_B.zip`,
  `save-profil-1-20261209-085749.zip`, profil save "Profil 1", 2 mod uji, 3 driver Turnip.
