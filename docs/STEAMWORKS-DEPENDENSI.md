# Peta dependensi Steamworks: NSUNSC.exe

Build yang dianalisis: `NSUNSC.exe` dengan sha256 `cecf0405…b20d1e`, AppID `1020790` (`0xF9376`, konstanta di `0x14061110d`).
Semua alamat di bawah ini adalah VA di image tersebut. Data diambil dari analisis statis tabel impor dan call site. Belum
ada satu pun fungsi Steam yang diimplementasikan. Setiap panggilan ke `steam_api64.dll` dari kode hasil
rekompilasi berhenti dengan trap yang mencantumkan nama impor dan alamat pemanggilnya.

## Impor langsung (`steam_api64.dll`, 12 fungsi)

| Impor | Call site | Kategori |
|---|---:|---|
| `SteamAPI_RestartAppIfNecessary` | 2 (WinMain `0x140611112`, `0x14117206b`) | **kepemilikan / peluncuran** |
| `SteamAPI_Init` | 2 (WinMain `0x140611130`, `0x14117205f`) | **autentikasi / sesi** |
| `SteamAPI_Shutdown` | 2 (WinMain `0x1406111d0`, `0x141172065`) | sesi |
| `SteamAPI_GetHSteamUser` | 10 | sesi (pengambil antarmuka) |
| `SteamInternal_ContextInit` | 308 | **pengambil antarmuka**, dipanggil juga dari initializer statis |
| `SteamInternal_FindOrCreateUserInterface` | 11 | pengambil antarmuka (lihat tabel versi) |
| `SteamAPI_RegisterCallback` / `UnregisterCallback` | 18 / 54 | **callback** |
| `SteamAPI_RegisterCallResult` / `UnregisterCallResult` | 14 / 30 | **callback** (hasil panggilan asinkron) |
| `SteamAPI_RunCallbacks` | 2 (`nuccSys::CheckSystemCallback` `0x14129b9a4`) | callback (pompa per frame) |
| `SteamGameServer_RunCallbacks` | 2 (`0x14129b9aa`) | callback (server game) |

## Antarmuka yang diminta (string versi di `.rdata` + call site `FindOrCreateUserInterface`)

| Antarmuka | Call site | Kategori | Fungsi untuk game |
|---|---|---|---|
| `SteamUser023` | `0x1408499d8` | **autentikasi** | SteamID, tiket sesi/auth untuk online |
| `STEAMAPPS_INTERFACE_VERSION008` | `0x1408499a8` | **kepemilikan** | langganan/DLC, bahasa game |
| `STEAMREMOTESTORAGE_INTERFACE_VERSION016` | `0x1410e2788` | **penyimpanan** | Steam Cloud (`ccNetOnlineStorage`) |
| `STEAMUSERSTATS_INTERFACE_VERSION012` | `0x1410ca368` | opsional | achievement, statistik, leaderboard |
| `SteamFriends017` | `0x140840ff8` | opsional | nama persona, overlay, rich presence |
| `SteamMatchMaking009` | (string ada di `.rdata`) | opsional (online) | lobi |
| `SteamNetworking006` | `0x1410b1ed8` | opsional (online) | P2P |
| `SteamUtils010` | (string ada di `.rdata`) | opsional | AppID, notifikasi overlay |
| `SteamInput006` | `0x140b2d5a8` | opsional | input controller lewat Steam |
| `STEAMVIDEO_INTERFACE_V002` | `0x141138198` | opsional | video Steam |

## Gerbang di WinMain (`0x1406110d0`)

```
SteamAPI_RestartAppIfNecessary(1020790) == true  ->  log "SteamAPI_RestartAppIfNecessary failed", return 0  (game keluar)
SteamAPI_Init() == false                         ->  log "SteamAPI_Init failed",
                                                     MessageBoxW("Could not initialize Steam.", "SYSTEM ERROR"), return 0
lalu: LoadStringW x2 -> 0x1413f1830(0x140610b60) -> 0x140ae3ba0 -> SteamAPI_Shutdown
```

Kedua cabang gagal mengakhiri game. Tanpa jawaban Steam yang sah, jalur inisialisasi asli tidak bisa melewati WinMain.

## Dampak terhadap startup yang sudah dijalankan

`SteamInternal_ContextInit` dipanggil dari initializer C++ statis (`__xc`), jauh sebelum WinMain. Fungsi ini
menyimpan penghitung dan pointer antarmuka ke struktur konteks milik game (memori `.data` game). Isi struktur itu
bergantung pada implementasi `steam_api64.dll` asli, yang tidak dimiliki dan tidak disertakan proyek ini. Karena
itu panggilan ini dihitung sebagai **hambatan**, bukan sesuatu yang boleh ditebak.

## Keputusan yang diperlukan (belum diambil, tidak ada yang dibuat "selalu berhasil")

1. **Kepemilikan dan peluncuran (`RestartAppIfNecessary`, `ISteamApps`)**
   - A. *Steam asli lewat jaringan*: klien Steam di PC milik pengguna menjawab lewat jembatan IPC. Kepemilikan
     tetap diverifikasi Steam. Dampaknya: PC harus menyala dan login, perlu latensi jaringan, dan protokol IPC
     Steam tidak terdokumentasi.
   - B. *Bukti kepemilikan offline yang diekspor dari Steam*: misalnya berkas tiket aplikasi terenkripsi Steam
     dari PC pengguna, diverifikasi dengan kunci publik Steam. Dampaknya perlu riset format tiket. Tanpa
     verifikasi kriptografis yang nyata, opsi ini sama dengan "selalu berhasil" dan **ditolak**.
   - C. *Jalur yang tidak memerlukan Steam*: game berhenti di gerbang ini. Status "Runtime game belum terpasang"
     tetap dipertahankan.
   - **Rekomendasi saat ini: C**, sambil melanjutkan subsistem yang tidak bergantung pada Steam. Opsi A atau B
     dibuka hanya jika ada keputusan eksplisit dari pemilik proyek.
2. **Autentikasi (`SteamAPI_Init`, `ISteamUser`)**: mengikuti keputusan nomor 1. Sesi lokal tanpa Steam
   berarti fitur online (lobi, P2P, leaderboard) tidak tersedia. Fitur itu tidak dipalsukan.
3. **Callback**: ini mekanisme lokal (daftar objek `CCallbackBase` beserta `RunCallbacks`), sehingga bisa
   diimplementasikan nyata tanpa Steam. Panggilan registrasi menyimpan objek, dan `RunCallbacks` hanya
   mengirim event yang benar-benar terjadi. Tanpa sesi Steam tidak ada event yang dikirim. Ini **bukan** sukses
   palsu, karena game menerima "tidak ada event", sama seperti saat Steam tidak mengirim apa pun.
4. **Penyimpanan (`ISteamRemoteStorage`)**: save lokal Android di folder game (`ccNetOnlineStorage` memakai
   Steam Cloud). Pilihannya: (a) `ISteamRemoteStorage` dengan `IsCloudEnabledForAccount=false`, sehingga game
   memakai jalur save lokalnya sendiri jika ada; atau (b) penyimpanan berkas lokal lewat antarmuka cloud.
   Pilihan (b) mengubah semantik sinkronisasi. Yang perlu diputuskan: apakah save pengguna dari PC diimpor
   satu kali.
5. **Opsional (`UserStats`, `Friends`, `MatchMaking`, `Networking`, `Utils`, `Input`, `Video`)**: dilaporkan
   sebagai "tidak tersedia" dengan nilai kembali yang memang didefinisikan Steamworks untuk kondisi offline,
   misalnya pointer antarmuka NULL bila game memeriksanya. Fitur ini baru dimodelkan setelah dibuktikan
   bahwa game menangani nilai tersebut, lewat jalur kode yang diuji.

## Subsistem yang tidak bergantung pada Steam dan sudah berjalan

- CRT startup sampai `__xi` beserta sebagian `__xc`, dari loader TLS callback sampai initializer statis C++
  (lihat `tools/native_poc/README.md`, bagian "Startup CRT asli").
- Pipeline aset CPK, RNG, dan hash.
