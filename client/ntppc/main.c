/* main.c: o programa inteiro num arquivo só, como o porte para Windows NT PowerPC precisa. */
#include <windows.h>

/* No NT, um argumento de 8 bytes (POINT por valor, double, __int64) começa num registrador ímpar: r3, r5, r7 ou r9. O GCC não
 * pula o registrador, então PtInRect(rc, pt) chegaria torto ao USER32. WindowFromPoint(pt) não muda: já começa no r3. */
static BOOL point_in_rect(const RECT *rc, POINT pt)
{
    return pt.x >= rc->left && pt.x < rc->right && pt.y >= rc->top && pt.y < rc->bottom;
}
#define PtInRect point_in_rect

#include "RADAR98.C"
#include "crt.c"
