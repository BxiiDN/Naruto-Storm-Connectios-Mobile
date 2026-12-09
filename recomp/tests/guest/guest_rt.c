/* Fungsi memori minimal untuk program uji guest (tanpa CRT). Dikompilasi dengan -fno-builtin. */
#include <stddef.h>
#include <stdint.h>

void* memcpy(void* d, const void* s, size_t n) { uint8_t* a = d; const uint8_t* b = s; while (n--) *a++ = *b++; return d; }
void* memmove(void* d, const void* s, size_t n) {
    uint8_t* a = d; const uint8_t* b = s;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
void* memset(void* d, int v, size_t n) { uint8_t* a = d; while (n--) *a++ = (uint8_t)v; return d; }
int memcmp(const void* x, const void* y, size_t n) {
    const uint8_t* a = x; const uint8_t* b = y;
    for (; n; n--, a++, b++) if (*a != *b) return *a - *b;
    return 0;
}
int _fltused = 0;
double sqrt(double x) { double r; __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x)); return r; }
