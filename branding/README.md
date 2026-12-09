# Branding lokal

Letakkan artwork yang Anda miliki di `branding/artwork.webp`, lalu jalankan:

```bash
./tools/make_branding.sh
```

Skrip membuat `app/src/branding/res` (hero beranda + ikon launcher). Folder ini dan
`branding/artwork.webp` sengaja di-gitignore karena artwork resmi game adalah milik
pemegang hak ciptanya dan repo ini publik. Tanpa file tersebut, build memakai
artwork pengganti asli proyek (`app/src/placeholder/res`).
