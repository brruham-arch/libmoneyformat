/*
 * libmoneyformat.so
 * Hook CFont::PrintString di libGTASA.so
 * Format "$00022530" → "$22.530" saat render HUD
 * Author: brruham | 2026-05-09
 *
 * Pola: __attribute__((constructor)) + Dobby via dlopen
 * Tidak perlu OnModLoad/OnModPreLoad
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <dlfcn.h>
#include <android/log.h>

/* ------------------------------------------------------------------ */
/* LOGGING                                                             */
/* ------------------------------------------------------------------ */

#define LOG_TAG  "libmoneyformat"
#define LOGFILE  "/storage/emulated/0/moneyformat_log.txt"

static void logf_impl(const char* msg) {
    __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, "%s", msg);
    FILE* f = fopen(LOGFILE, "a");
    if (f) { fprintf(f, "%s\n", msg); fclose(f); }
}

static void logff(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    logf_impl(buf);
}

/* ------------------------------------------------------------------ */
/* KONSTANTA                                                           */
/* ------------------------------------------------------------------ */

/*
 * Offset CFont::PrintString dari base libGTASA.so
 * Symbol: _ZN5CFont11PrintStringEffPt
 * Thumb bit sudah include (angka ganjil = Thumb mode)
 */
#define PRINTSTRING_OFFSET  0x5AA191U

/* Maksimal digit yang di-parse (cukup untuk INT32_MAX = 2147483647) */
#define MAX_DIGITS 12

/* ------------------------------------------------------------------ */
/* TIPE DAN BUFFER GLOBAL                                             */
/* ------------------------------------------------------------------ */

typedef void (*PrintStringFn)(float x, float y, uint16_t* text);

static PrintStringFn    g_orig    = nullptr;

/*
 * Static buffer — zero heap alloc di hot path render
 * Aman karena CFont::PrintString dipanggil dari main thread (non-concurrent)
 */
static uint16_t g_out_buf[32];   /* output UCS-2 hasil format          */
static uint8_t  g_dig_buf[MAX_DIGITS + 1]; /* digit asli 0-9 per slot  */

/* ------------------------------------------------------------------ */
/* HELPER: find_lib_base                                              */
/* ------------------------------------------------------------------ */

/*
 * Baca /proc/self/maps, cari baris yang mengandung 'name',
 * parse hex address pertama sebagai base.
 * Return 0 jika gagal.
 */
static uintptr_t find_lib_base(const char* name) {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) {
        logff("[MF] ERROR: gagal buka /proc/self/maps");
        return 0;
    }

    char line[512];
    uintptr_t result = 0;

    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, name)) {
            /* Format baris: "aabbccdd-... r-xp ... /path/to/lib.so" */
            result = (uintptr_t)strtoul(line, nullptr, 16);
            break;
        }
    }
    fclose(f);
    return result;
}

/* ------------------------------------------------------------------ */
/* HELPER: read_digits                                                */
/* ------------------------------------------------------------------ */

/*
 * Baca string UCS-2 format "$[optional-][digits]"
 * Caller sudah memastikan ptr[0] == '$' (0x24)
 *
 * Keluar:
 *   dig[0..n-1] = nilai digit 0-9
 *   *neg        = 1 jika ada tanda minus
 *
 * Return:
 *   jumlah digit  (>= 1)
 *   -1            jika bukan pure digit setelah prefix
 */
static int read_digits(const uint16_t* ptr, uint8_t* dig, int* neg) {
    *neg = 0;
    int i = 1; /* skip '$' */

    /* Cek minus opsional */
    if (ptr[i] == 0x2Du) { /* '-' */
        *neg = 1;
        i++;
    }

    int count = 0;
    while (count < MAX_DIGITS) {
        uint16_t c = ptr[i + count];
        if (c == 0x0000u) break;           /* null terminator */
        if (c < 0x30u || c > 0x39u) {      /* bukan '0'-'9' */
            return -1;
        }
        dig[count] = (uint8_t)(c - 0x30u);
        count++;
    }

    if (count == 0) return -1;
    return count;
}

/* ------------------------------------------------------------------ */
/* HELPER: skip_zeros                                                 */
/* ------------------------------------------------------------------ */

/*
 * Return index digit signifikan pertama (abaikan leading zero).
 * Minimal sisakan 1 digit agar "0" tetap tampil.
 */
static int skip_zeros(const uint8_t* dig, int count) {
    int i = 0;
    while (i < count - 1 && dig[i] == 0) {
        i++;
    }
    return i;
}

/* ------------------------------------------------------------------ */
/* HELPER: build_outbuf                                               */
/* ------------------------------------------------------------------ */

/*
 * Bangun string UCS-2 hasil format ke out[].
 * Format: "$22.530" atau "$-22.530"
 *
 * Params:
 *   out    = buffer tujuan (uint16_t[])
 *   dig    = array digit 0-9
 *   count  = total digit (termasuk leading zero)
 *   dstart = index digit signifikan pertama
 *   neg    = 1 jika negatif
 *
 * Return: panjang string (tidak termasuk null terminator)
 */
static int build_outbuf(uint16_t* out, const uint8_t* dig,
                         int count, int dstart, int neg) {
    int p = 0;

    out[p++] = 0x24u; /* '$' */

    if (neg) {
        out[p++] = 0x2Du; /* '-' */
    }

    /*
     * Hitung jumlah digit yang akan ditulis
     * (count - dstart)
     * Sisipkan '.' (0x2E) setiap 3 digit dari kanan.
     *
     * Contoh: 5 digit signifikan "22530"
     *   pos dari kanan: 4,3,2,1,0
     *   sisipkan titik sebelum pos 2 (dari kanan) → "22.530"
     */
    int ndig = count - dstart;

    for (int idx = 0; idx < ndig; idx++) {
        /* Jarak ke ujung kanan */
        int from_right = ndig - 1 - idx;

        /* Sisipkan titik sebelum kelompok ribuan (kecuali di posisi 0) */
        if (from_right > 0 && from_right % 3 == 0) {
            out[p++] = 0x2Eu; /* '.' */
        }

        out[p++] = (uint16_t)(0x30u + dig[dstart + idx]);
    }

    out[p] = 0x0000u; /* null terminator */
    return p;
}

/* ------------------------------------------------------------------ */
/* HOOK FUNCTION                                                       */
/* ------------------------------------------------------------------ */

static void hook_PrintString(float x, float y, uint16_t* text) {
    /* Guard: g_orig belum terset (seharusnya tidak terjadi) */
    if (!g_orig) return;

    /* Guard: bukan string uang → langsung ke original */
    if (!text || text[0] != 0x24u) {
        g_orig(x, y, text);
        return;
    }

    int neg   = 0;
    int count = read_digits(text, g_dig_buf, &neg);

    /* Guard: bukan format digit murni → original */
    if (count < 0) {
        g_orig(x, y, text);
        return;
    }

    int dstart = skip_zeros(g_dig_buf, count);
    build_outbuf(g_out_buf, g_dig_buf, count, dstart, neg);

    g_orig(x, y, g_out_buf);
}

/* ------------------------------------------------------------------ */
/* AML EXPORTS (opsional tapi baik untuk identifikasi)                */
/* ------------------------------------------------------------------ */

#define EXPORT __attribute__((visibility("default")))

extern "C" {

EXPORT const char* __GetModInfo() {
    return "moneyformat|1.0|HUD money formatter|brruham";
}

} /* extern "C" */

/* ------------------------------------------------------------------ */
/* CONSTRUCTOR — ENTRY POINT UTAMA                                    */
/* ------------------------------------------------------------------ */

/*
 * Dipanggil otomatis saat AML dlopen() .so ini.
 * libGTASA.so sudah di-load sebelumnya → timing aman.
 */
__attribute__((constructor))
static void mod_init() {
    /* Bersihkan log lama */
    remove(LOGFILE);
    logf_impl("[MF] libmoneyformat v1.0 init");

    /* --- 1. Cari base libGTASA.so --- */
    uintptr_t base = find_lib_base("libGTASA.so");
    if (!base) {
        /* Coba tanpa .so */
        base = find_lib_base("libGTASA");
    }
    if (!base) {
        logf_impl("[MF] ERROR: libGTASA base tidak ditemukan");
        return;
    }
    logff("[MF] libGTASA base = 0x%08lx", (unsigned long)base);

    /* --- 2. Hitung address CFont::PrintString --- */
    /*
     * PRINTSTRING_OFFSET sudah ganjil (Thumb bit set).
     * Dobby mendeteksi Thumb otomatis dari bit0.
     */
    void* target = (void*)(base + PRINTSTRING_OFFSET);
    logff("[MF] CFont::PrintString target = %p", target);

    /* --- 3. Load Dobby via dlopen (runtime, tidak butuh link) --- */
    void* hDobby = dlopen("libdobby.so", RTLD_NOW | RTLD_GLOBAL);
    if (!hDobby) {
        logf_impl("[MF] ERROR: dlopen libdobby.so gagal");
        return;
    }

    typedef int (*DobbyHookFn)(void*, void*, void**);
    DobbyHookFn dobbyHook = (DobbyHookFn)dlsym(hDobby, "DobbyHook");
    if (!dobbyHook) {
        logf_impl("[MF] ERROR: DobbyHook sym tidak ditemukan");
        return;
    }

    /* --- 4. Pasang hook --- */
    void* orig = nullptr;
    int ret = dobbyHook(target, (void*)hook_PrintString, &orig);
    if (ret != 0) {
        logff("[MF] ERROR: DobbyHook gagal, ret=%d", ret);
        return;
    }

    /* --- 5. Simpan original --- */
    g_orig = (PrintStringFn)orig;
    logff("[MF] Hook terpasang. orig=%p", orig);
    logf_impl("[MF] libmoneyformat AKTIF");
}
