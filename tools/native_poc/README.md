# Jalur native: bukti konsep rekompilasi statis

Bukan runtime game. Ini adalah bukti bahwa kode mesin x86-64 **nyata** dari `NSUNSC.exe` dapat
direkompilasi statis ke C, dikompilasi ke ARM64, lalu dijalankan di Android dengan hasil yang
identik bit-per-bit dengan byte x86-64 aslinya. Tanpa emulator, Wine, Box64, FEX, VM, atau streaming.
Launcher tetap menampilkan "Runtime game belum terpasang".

## Build yang dianalisis

| | |
|---|---|
| File | `NSUNSC.exe` (Steam app 1020790, buildid 25086767) |
| SHA-256 | `cecf0405b5ac00b9b9c95e8ff594bde5f8543413b6308f74991c701218b20d1e` |
| PE | x86-64 PE32+, GUI, MSVC linker 14.29, timestamp 2026-09-02, ImageBase `0x140000000` |
| VS_VERSIONINFO | 1.0.0.0 (tidak informatif; versi nyata: cabang `MasterV171`, Perforce 159020) |
| PDB (tidak tersedia) | `D:\next5\branches\MasterV171\trunk\narutoNext4\prog\obj\x64_Release\narutoNSA_Release_x64.pdb` |
| Proteksi | Tidak ada packer/SteamStub (`.text` entropi 6,44, tanpa section `.bind`) |

## Metode rekompilasi

- `x64recomp.py`: lifter capstone → C, **statis dan ahead-of-time**. Tidak ada penerjemah CPU saat runtime.
  - Kontrol alur ditelusuri secara rekursif dari fungsi akar. Batas fungsi diambil dari `.pdata`. Lompatan ke luar fungsi menjadi tail call. Thunk impor (`jmp [IAT]`) dikenali.
  - Flag ZF/SF/CF/OF dimodelkan per instruksi. Analisis dataflow menentukan apakah flag valid di sebuah label: semua jalur masuk harus sudah menulis flag.
  - Setiap `call` memeriksa alamat kembali (`last_ret`), sehingga manipulasi alamat kembali tertangkap.
  - Impor dipanggil sebagai `imp_<DLL>_<nama>(cpu)`. Setelahnya, register volatile diracun (`0xBADC0FFEE0DDF00D`), sehingga pemakaian nilai sisa langsung kelihatan.
  - Instruksi, operand, atau pembacaan flag yang tidak dimodelkan **menghentikan generator**. Tidak ada stub.
- `recomp_rt.c`: memori guest per halaman 4 KiB yang diisi dari section PE asli, dengan TLB 256 entri.
  - Tulis ke halaman read-only atau tak terpetakan memicu trap. `div` dengan pembagi 0 memicu trap `#DE`.
  - Stack guest terpisah. Keseimbangan `rsp` diperiksa di setiap panggilan.
- Ground truth (hanya di host x86-64 Linux): `native_ref.c` dan `cpk_ref.c` memetakan exe di ImageBase aslinya, lalu memanggil **byte x86-64 asli** dengan ABI Windows x64.
- Kode C hasil rekompilasi adalah turunan kode game. Karena itu kode ini dibuat di `build/native_poc/` (di-gitignore) dari salinan milik pengguna, dan tidak di-commit.

```bash
PYTHON=python3 ANDROID_HOME=~/Android/Sdk ADB=adb tools/native_poc/run_poc.sh /path/NSUNSC.exe --device
PYTHON=python3 ANDROID_HOME=~/Android/Sdk ADB=adb tools/native_poc/run_cpk.sh /path/NSUNSC.exe /path/folder_game sample --device
# mode lain: full:data/launch/dataRegion.cpk (semua entri terkompresi <=16 MiB dari satu arsip)
```

## Bukti 1: RNG dan hash Nucc (6 fungsi)

Nama fungsi diambil dari [naruto-storm-symbols](https://github.com/nuns-re/naruto-storm-symbols) untuk hash exe ini. Perilakunya diturunkan dari disassembly, bukan dari nama.

| VA | Nama | Peran |
|---|---|---|
| `0x14132d1f0` | `nuccRand` | RNG engine (MT19937 `>> 1`) |
| `0x14132d200` | (inti genrand) | twist dan tempering MT19937. State 624 kata di BSS `0x14974c700`, indeks `0x1420ce620` (awal 625), `mag01` `0x1420ce628` |
| `0x14132d580` | (seed) | `init_genrand`. Dipanggil otomatis dengan 5489 bila belum di-seed |
| `0x1410ac040` | `ccRandICore` | `(rand \| 0x80000000) % (n+1)`, dipakai `ccCpuRand` (AI CPU) |
| `0x14127da70` | thunk | `jmp nuccRand` |
| `0x140eba300` | hash nama Nucc | DJB2-xor dari belakang, huruf kecil, dipakai `Nucc::CalcHashFromStr` |

Total 129 instruksi x86-64. Input uji (`vectors.h`) sama untuk referensi dan hasil rekompilasi. Seluruhnya juga dibandingkan dengan **oracle independen** (MT19937 dari spesifikasi dan hash dari definisi):

| Seksi | Input | Keluaran | SHA-256 seksi |
|---|---|---|---|
| A | tanpa seed (auto-seed 5489), dengan perbandingan state 624 kata | 5.000 | `b71f44d4…` |
| B | 12 seed batas (0, 1, 5489, 0x7fffffff, 0x80000000, 0xffffffff, …) × 1300, ditambah state | 15.600 | `5e4b2f33…` |
| C | 1000 seed acak × 700 | 700.000 | `3f2e41bb…` |
| D | 2.000.000 keluaran berturut-turut (seed 42, melewati ±3200 twist) | 2.000.000 | `cc64eedf…` |
| E | 50 kali re-seed di tengah deret | 76.198 | `9d76fc39…` |
| F | `ccRandICore`: n = 0, 1, 2, 0x7ffffffe, 0x7fffffff, 0x80000000, 0xfffffffe, ditambah 100k acak | 102.400 | `f85370fe…` |
| G | hash: panjang 0, 1, 2 byte, semua nilai byte, seed batas | 67.078 | `2b894f40…` |
| H | hash: 20k buffer acak (byte 0x00–0xff, huruf besar) dan 1 MiB | 20.001 | `6d0727bc…` |
| I | hash semua string nyata di `.rdata`, dua seed | 83.460 | `bcd3ee21…` |

Hasil per 09 Des 2026:
- **3.069.737 keluaran, 0 selisih dengan oracle.**
- Laporan host x86 asli, hasil rekompilasi di host, dan hasil rekompilasi di **Xiaomi Pad 6** (arm64-v8a, Android 17, exe dari `/storage/emulated/0/NSConnection`) identik byte per byte. SHA-256 laporan: `4e7759f4ac99ee74602a86ee2816e611055c8b71418240fce0c7b0e0e0ae6e2b`.
- Kesetaraan fault untuk `ccRandICore(0xFFFFFFFF)` (pembagi 0): kode asli mati dengan SIGFPE, sedangkan hasil rekompilasi menghasilkan `TRAP #DE` (exit 3). Perilaku ini juga terjadi di Pad 6. Hasil rekompilasi tidak mengembalikan nilai palsu.
- Uji mutasi pada C hasil (multiplier seed, mask tempering, konstanta `-1`) selalu menghasilkan diff.

## Bukti 2: pipeline arsip aset CPK (dekripsi dan dekompresi, 7 fungsi)

Subsistem ini dipakai game untuk membaca **setiap** aset terkompresi. Kode di bawah ini milik game. Tidak ada parser buatan sendiri yang ikut dihitung.

| VA | Peran | Bukti asal |
|---|---|---|
| `0x14136a140` | callback dekripsi in-place Nucc: keystream xorshift-128 (seed `0x154f048d, 0x02b3d1cd, 0x43a3d2f9, 0x617e9602`), XOR per 4 byte. Data berawalan `CRI`/`NUCC` dilewati dengan `nuccPrintf` | didaftarkan `nuccCriFsLoaderImpl::Load` (`0x14136a030`) lewat `criFsLoader_SetInplaceDecryptionCbFunc` (`0x14117ae58`) |
| `0x14127bf80` | `nuccPrintf` (build retail: hanya menyimpan argumen) | dipanggil callback |
| `0x1414ed3d4` → `0x1414ee058` | CRILAYLA `GetDecompressedSize` (u32 di offset 8, ditambah 0x100) | vtable codec melalui thunk `0x14118a194` |
| `0x1414ed338` → `0x1414ede40` | CRILAYLA `Decompress`: salin header 0x100 byte, lalu inti dekompresi bit-mundur | thunk `0x14118a188` |
| `0x141442fca` | thunk `VCRUNTIME140!memcpy` | satu-satunya impor di closure |

Total 338 instruksi. Satu-satunya impor, `memcpy`, diimplementasikan secara native (`imp_VCRUNTIME140_memcpy`, salinan byte nyata, bukan stub).

Alur harness (`cpk_pipeline.h`, sama untuk referensi dan hasil rekompilasi):
1. Baca byte mentah entri dari arsip `.cpk` nyata.
2. Jalankan dekripsi game.
3. Jalankan `GetDecompressedSize` game.
4. Jalankan `Decompress` game. Langkah 3 dan 4 hanya untuk entri dengan `FileSize != ExtractSize`.
5. Catat SHA-256 keluaran.

`cpk_select.py` hanya membaca TOC @UTF untuk **memilih** offset dan ukuran entri. Skrip ini alat uji, bukan kode game yang direkompilasi. Validasi yang tidak bergantung pada harness:
- ukuran hasil dekompresi game harus sama dengan `ExtractSize` di TOC;
- setiap `.xfbin` hasil harus diawali magic `NUCC`.

| Uji | Input | Hasil |
|---|---|---|
| sampel | 151 entri dari 6 arsip (`dataRegion`, `data1`, `data3`, `platform1`, `platform2`, `sim/data2`): 5 terkecil, 3 terbesar, dan sebaran merata (118 terkompresi, 33 tidak terkompresi) | 113,5 MB masuk, 288,1 MB keluar. Ukuran 118/118 cocok, `NUCC` 151/151. Digest `2930493731d71c25…` |
| penuh | **semua** 4.012 entri terkompresi di `launch/dataRegion.cpk` dan `launch/platform1.cpk` | 595,8 MB masuk, **2,61 GB** keluar. Ukuran 4012/4012 cocok, `NUCC` 4012/4012, gagal 0. Digest `54873e6146b1c18e…` |

- Referensi x86 asli, hasil rekompilasi di host, dan hasil rekompilasi ARM64 di **Pad 6** (membaca `.cpk` dari `/storage/emulated/0/NSConnection`) **identik** untuk kedua uji. Laporan sampel ber-SHA-256 `171c3fc2c767cfe21254a44329b6b03e3874c9d705705636855b0f3fe81ff5e9`.
- Waktu uji penuh: referensi x86 asli 21,6 s; Pad 6 74,7 s. Memori guest per halaman memang lambat; lihat milestone M3.
- Uji mutasi: mengubah satu seed keystream (`0x617e9602` menjadi `…03`) memicu trap. Mengubah konstanta header `0x100` mengubah 16 dari 20 hasil.

Bukti ini mencakup **pembacaan arsip aset** (dekripsi dan dekompresi) oleh kode game di ARM64. Bukti ini **tidak** mencakup lapisan CRI File System (binder, loader, I/O asinkron). Lapisan tersebut belum dilift.

## Peta hambatan menuju inisialisasi game (bukti kode)

Enam ditambah tujuh fungsi yang lolos **tidak** berarti exe dapat dikonversi. Angka berikut diukur pada exe di atas.

**Cakupan lifter** (`coverage.py`, setiap fungsi `.pdata` primer dilift sendiri tanpa rekursi):
- 86.032 fungsi. Fungsi yang badannya bisa dilift oleh lifter saat ini: 42.497 (49%). Status "bisa dilift" belum berarti benar; yang benar-benar diverifikasi lewat uji baru 13 fungsi.
- Alasan gagal terbesar:
  - call/jump tidak langsung (vtable, pointer fungsi, switch table): 27.488 fungsi;
  - SSE skalar/packed (`movss`, `movups`, `movaps`, `xorps`, `movsd`, …): ±12.900;
  - `movabs`: 1.717;
  - segment override `gs:` (TEB/TLS, `_Init_thread_*`): 622;
  - selebihnya `sbb`, `mul`, `idiv`, `bt`, `rep movs/stos`, `lock`, `cpuid`, `rol`/`ror`, dan lain-lain.

**Graf statis dari `WinMain` (`0x1406110d0`)** (`initgraph.py`, hanya call langsung; ini batas bawah):
- 2.280 fungsi terjangkau, kedalaman 24, **643 call site tidak langsung** yang targetnya tidak bisa ditentukan secara statis.
- Dari 2.280 fungsi itu, 1.003 bisa dilift saat ini.
- `WinMain` langsung memanggil `SteamAPI_RestartAppIfNecessary` dan `SteamAPI_Init`, lalu `nnMain` (`0x140ae3ba0`). `nnMain` menjalankan `Memory::Initialize`, `Framework::Initialize` (`0x1410a03a0`), `ccApplication::Initialize` (`0x140590220`), lalu `ccSceneManager::Execute`.
- **Threading**: `_beginthreadex` dipanggil dari 22 fungsi yang terjangkau, jalur terpendek `WinMain → nnMain → Framework::Initialize → 0x141442fc4` (thunk). Juga dipakai CriticalSection, Event, dan `SetThreadAffinityMask`/`Priority` (KERNEL32), serta OpenMP `vcomp140`.
- **Grafis** (`D3D11CreateDevice`), **audio** (`CoCreateInstance`, ADX2/WASAPI), **I/O file** (`CreateFileW`), dan **input** (`XInputGetState`) **tidak terjangkau dari WinMain lewat call langsung**. Semuanya berada di balik dispatch tidak langsung (vtable `ccApplication`/`Framework`, objek CRI). Inisialisasi grafis dan audio tidak bisa dicapai tanpa dispatch tidak langsung.
- Call site impor di graf ini didominasi CRT/MSVCP (`api-ms-win-crt-*`, `MSVCP140`: ±4.500), bukan Win32 inti (`KERNEL32` 119).
- **Memori**: SizeOfImage ±166 MB, dengan ImageBase tetap `0x140000000` dan pointer absolut di data (`movabs`, relokasi). Harness referensi sudah membuktikan identity map berfungsi di host. Di Android ARM64, VA ini juga bisa dipetakan (`mmap` di bawah 47 bit), tetapi hal itu belum diuji.

**Fungsi yang belum tersedia di jalur init**, beserta identitas dan jalur pemanggilannya:
- `steam_api64!SteamAPI_RestartAppIfNecessary` dan `steam_api64!SteamAPI_Init`: `WinMain 0x1406110d0`. Tidak ada di Android. Penggantinya menyangkut lisensi, jadi harus diputuskan pemilik proyek. **Tidak boleh di-stub "sukses".**
- `_Init_thread_header` (`0x141441c00`) dan `_Init_thread_footer` (`0x141441ba0`): `WinMain`. Keduanya butuh `gs:`/TLS.
- Fungsi di jalur `WinMain` yang belum bisa dilift: `0x1405b28d0` (SSE `movups`), `Framework::Initialize` (call tidak langsung), `ccApplication::Initialize` (call tidak langsung), `nuccSysUserSetting::Init` (`0x140ae3920`, SSE).

**Milestone berikutnya (urut berdasarkan bukti di atas):**
1. **M1, dispatch tidak langsung**: tabel VA→fungsi untuk semua entri `.pdata` dan switch table. Ini membuka 27.488 fungsi dan satu-satunya jalan menuju grafis, audio, dan I/O. Uji: `ccSceneManager`/vtable nyata terhadap referensi.
2. **M2, SSE skalar dan packed, `movabs`, `gs:` TLS**: membuka sekitar 15.000 fungsi, termasuk `nuccSysUserSetting::Init`. Uji: fungsi matematika (`Matrix`/`Vector`) dibandingkan bit demi bit terhadap referensi, termasuk NaN, denormal, dan pembulatan.
3. **M3, memori identity map** di `0x140000000` pada ARM64. Ini menggantikan memori per byte, jadi performa naik. Uji ulang Bukti 1 dan 2.
4. **M4, CRI FS di atas I/O native**: lift `criFsBinder`/`criFsLoader` dan jalankan pembacaan file CPK lewat kode game, bukan lewat harness. Ini kelanjutan alami Bukti 2.
5. **M5, lapisan CRT/MSVCP dan KERNEL32** (thread, sync, heap) dalam bentuk native, lalu `Memory::Initialize` dan `Framework::Initialize` nyata.
6. Steamworks (butuh keputusan) dan D3D11→Vulkan (COM, DXBC→SPIR-V, `D3DCompile` saat runtime) baru dapat dikerjakan setelah M1 sampai M5.

Launcher tetap menampilkan **"Runtime game belum terpasang"**. Belum ada runtime yang dapat diintegrasikan.

## Riwayat lifter

- Awal (6 fungsi): flag dianggap tidak valid di setiap label.
- Kemudian ditambah:
  - batas fungsi dari `.pdata` dan aturan tail call;
  - cek alamat kembali;
  - dukungan IAT dan peracunan register volatile;
  - `cdqe`/`cwde`/`cdq`/`cqo`, `div` dengan trap `#DE`, `btc`/`btr`/`bts`, `cmovcc`/`setcc`, `neg`/`not`;
  - analisis dataflow flag;
  - TLB pada memori guest.
- Seluruh Bukti 1 dijalankan ulang setelah setiap perubahan dan tetap identik.
