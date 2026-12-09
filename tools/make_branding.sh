#!/usr/bin/env bash
# Membuat resource branding dari artwork yang Anda sediakan (branding/artwork.webp).
# Hasil: app/src/branding/res (di-gitignore). Artwork resmi game milik pemegang hak cipta,
# jadi tidak di-commit ke repo publik; APK lokal tetap memakainya.
# Butuh ImageMagick (convert).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="${1:-$ROOT/branding/artwork.webp}"
OUT="$ROOT/app/src/branding/res"
[ -f "$SRC" ] || { echo "Artwork tidak ditemukan: $SRC"; exit 1; }
rm -rf "$OUT"
mkdir -p "$OUT/drawable-nodpi" "$OUT/drawable" "$OUT/mipmap-anydpi-v26"
W=$(identify -format '%w' "$SRC"); H=$(identify -format '%h' "$SRC")
# Hero (beranda): versi penuh, dikompres.
convert "$SRC" -resize '1400x1400>' -quality 88 "$OUT/drawable-nodpi/artwork_main.webp"
# Ikon: potongan persegi di sekitar wajah & logo (proporsi dari gambar 1254x1254 yang diberikan).
CS=$(( W * 760 / 1254 )); CX=$(( W * 250 / 1254 )); CY=$(( H * 150 / 1254 ))
convert "$SRC" -crop "${CS}x${CS}+${CX}+${CY}" +repage -resize 432x432 -quality 92 "$OUT/drawable-nodpi/ic_launcher_art.webp"
cat > "$OUT/drawable/ic_launcher_fg.xml" <<'X'
<?xml version="1.0" encoding="utf-8"?>
<shape xmlns:android="http://schemas.android.com/apk/res/android" android:shape="rectangle">
    <solid android:color="#00000000" />
</shape>
X
for n in ic_launcher ic_launcher_round; do
cat > "$OUT/mipmap-anydpi-v26/$n.xml" <<'X'
<?xml version="1.0" encoding="utf-8"?>
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@drawable/ic_launcher_art" />
    <foreground android:drawable="@drawable/ic_launcher_fg" />
</adaptive-icon>
X
done
echo "Branding dibuat di $OUT"
