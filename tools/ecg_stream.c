/* Reads little-endian float samples (250 Hz) on stdin, prints beat indices. */
#include <stdio.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "ecg.h"

int main(void)
{
    static ecg_t e;
    float x;
    uint32_t r;
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    ecg_init(&e, 60.0f);   /* MIT-BIH was recorded in the USA */
    while (fread(&x, sizeof x, 1, stdin) == 1)
        if (ecg_process(&e, x, &r)) printf("%u\n", (unsigned)r);
    return 0;
}
