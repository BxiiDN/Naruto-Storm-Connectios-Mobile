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

## Fungsi yang dibuktikan

Nama dari [naruto-storm-symbols](https://github.com/nuns-re/naruto-storm-symbols) untuk hash exe ini;
perilakunya diturunkan dari disassembly, bukan dari nama.

| VA | Nama | Peran |
|---|---|---|
| `0x14132d1f0` | `nuccRand` | RNG engine (MT19937 `>> 1`) |
| `0x14132d200` | (inti genrand) | twist + tempering MT19937, state global 624 kata |
| `0x14132d580` | (seed) | `init_genrand`; dipanggil otomatis dengan 5489 bila belum di-seed |
| `0x1410ac040` | `ccRandICore` | acak 0..n untuk gameplay (dipakai `ccCpuRand`, AI CPU) |
| `0x14127da70` | thunk | `jmp nuccRand` |
| `0x140eba300` | hash nama Nucc | DJB2-xor terbalik, huruf kecil; dipakai `Nucc::CalcHashFromStr` |

6 fungsi, 129 instruksi x86-64. Data global (`index=625`, tabel `mag01`, state di BSS) dibaca dari
section PE asli saat runtime.

## Cara kerja

- `x64recomp.py`: lifter capstone → C. Penelusuran kontrol-alur rekursif, call/tail-call antar fungsi,
  flag ZF/SF/CF/OF dimodelkan per instruksi. Instruksi, operand, atau pembacaan flag yang tidak
  dimodelkan **menghentikan generator** (tidak ada stub).
- `recomp_rt.c`: memori guest per halaman 4 KiB yang diisi dari section PE; tulis ke halaman
  read-only/tak terpetakan = trap. Stack guest terpisah, keseimbangan `rsp` dicek tiap panggilan.
- `native_ref.c` (hanya host x86-64 Linux): memetakan exe di ImageBase aslinya dan memanggil byte
  asli dengan ABI Windows x64, untuk ground truth.
- `vectors.h`: 36 vektor uji yang sama untuk keduanya: 5000 keluaran tanpa seed, 6 seed × (3000
  `nuccRand` + 2000 `ccRandICore`), dan hash dua seed atas 41.730 string nyata di `.rdata`.
  Ditambah oracle independen MT19937 (keluaran pertama seed 5489 = 3499211612).

```bash
ANDROID_HOME=~/Android/Sdk ADB=adb tools/native_poc/run_poc.sh /path/NSUNSC.exe --device
```

Kode C hasil rekompilasi adalah turunan kode game, jadi dibuat di `build/native_poc/` (di-gitignore)
dari salinan milik pengguna, dan tidak di-commit.

## Hasil (09 Des 2026)

- Host x86-64: hasil rekompilasi == byte asli (diff kosong).
- Xiaomi Pad 6 (arm64-v8a, Android 17), exe dari `/storage/emulated/0/NSConnection`: == byte asli.
  SHA-256 laporan ketiganya: `9fb94226e10a7dfa75f1e19307b66963af4c0ab9c2a92650b2e9adbba397e489`.
- Uji mutasi: mengubah satu konstanta pada C hasil (multiplier seed, mask tempering, nilai `-1`)
  selalu menghasilkan diff, jadi perbandingan ini sensitif.

## Yang belum terbukti (jarak ke game)

Statistik seluruh `.text` (dari `.pdata`): 117.665 fungsi, 5,38 juta instruksi, 363 mnemonic,
77.200 call tidak langsung (vtable C++ dan COM D3D11), 3.023 jump tidak langsung (switch table),
±419 ribu instruksi SSE, 448 x87, 9.838 potongan yang tidak ter-decode capstone di rentang fungsi (data atau
instruksi yang belum dikenali). Impor: 630 fungsi dari 36 DLL.

Pekerjaan yang dibutuhkan sebelum satu frame game bisa tampil:

1. **Lifter skala penuh**: seluruh ISA yang dipakai (SSE→NEON), dispatch call tidak langsung
   (tabel VA→fungsi), switch table, SEH/C++ EH (`.pdata`, `__CxxFrameHandler4`), TLS, atomics.
   Memori guest harus dipetakan langsung (identity map di `0x140000000`), bukan per byte seperti PoC.
2. **Lapisan Win32 native ARM64**: 630 impor (kernel32/user32/advapi32/ws2_32/wininet/winmm/
   ole32/crypt32/CRT), OpenMP `vcomp140`, DirectInput8/XInput → input Android.
3. **Grafis**: D3D11 lewat COM (hanya `D3D11CreateDevice` diimpor) → Vulkan. Shader tersedia sebagai
   DXBC (`.cso/.fxo/...` di `data/out`), dan exe juga memanggil `D3DCompile` saat runtime, sehingga
   dibutuhkan kompiler HLSL/DXBC→SPIR-V native. Driver Adreno bawaan tidak mendukung tekstur BC;
   Turnip (diuji 24.1, 24.3, 26.0 di Pad 6) mendukung BC.
4. **Audio/video/I-O**: CRI File System 2.81.5 (CPK), ADX2/Atom (ACB/AWB), CRI Mana (USM),
   Scaleform GFx, Lua 5.1.4/tolua++ berada di dalam exe (ikut direkompilasi); yang perlu backend
   native hanya I/O file, output audio, dan jendela/surface.
5. **Steamworks** (`steam_api64.dll`, `SteamAPI_RestartAppIfNecessary`/`SteamAPI_Init`): tidak ada
   Steam di Android. Mengganti lapisan ini menyentuh lisensi/kepemilikan, jadi butuh keputusan
   pemilik proyek, bukan keputusan teknis.
6. **Save**: `STORMC.S`/`UserInfo` terenkripsi atau terkompresi (entropi tinggi, tanpa header).
   Format baru bisa dipastikan setelah rutin save game ikut direkompilasi.
