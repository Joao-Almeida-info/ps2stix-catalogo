#include <kernel.h>
#include <debug.h>
#include <unistd.h>
int main(void) {
    init_scr();
    scr_printf("\n\n   OLA DO PS2 NO EMULADOR\n");
    for (int i = 0; ; i++) { scr_printf("   quadro %d\n", i); if (i % 20 == 19) scr_clear(); for (volatile int k = 0; k < 2000000; k++); }
    return 0;
}
