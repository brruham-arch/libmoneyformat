# libmoneyformat

AML mod untuk SA-MP Mobile Android.

Hook `CFont::PrintString` di `libGTASA.so` untuk memformat tampilan uang HUD dari `$00022530` menjadi `$22.530` secara real-time — tanpa mengubah nilai uang asli di memori.

## Cara kerja

- `__attribute__((constructor))` berjalan saat AML `dlopen()` .so ini
- Baca base `libGTASA.so` dari `/proc/self/maps`
- Hook `CFont::PrintString` (offset `0x5AA191`, Thumb) via Dobby
- Interceptor strip leading zeros dan sisipkan titik setiap 3 digit dari kanan
- Zero heap alloc di hot path — buffer statis global

## Build

### GitHub Actions (recommended)

Push ke `main` atau `dev` → Actions otomatis jalan.  
Download artifact `libmoneyformat-arm32` setelah selesai.

### Termux manual

```bash
cd libmoneyformat

$NDK/ndk-build \
  NDK_PROJECT_PATH=. \
  APP_BUILD_SCRIPT=./jni/Android.mk \
  NDK_APPLICATION_MK=./jni/Application.mk
```

Output: `libs/armeabi-v7a/libmoneyformat.so`

## Install

```
cp libs/armeabi-v7a/libmoneyformat.so \
   /storage/emulated/0/Android/data/com.sampmobilerp.game/mods/
```

AML akan load otomatis saat game start.

## Log

```
/storage/emulated/0/moneyformat_log.txt
```

Berisi base address, target address, dan status hook.

## Offset

| Simbol | Offset | Keterangan |
|--------|--------|-----------|
| `CFont::PrintString` | `0x5AA191` | Thumb, dari base `libGTASA.so` |

Verifikasi offset sebelum deploy:
```bash
readelf -s libGTASA.so | grep PrintString
# Atau:
nm -D libGTASA.so | grep _ZN5CFont11PrintStringEffPt
```
