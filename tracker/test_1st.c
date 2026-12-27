#include <stdio.h>
// Other standard includes go here
#include <stdlib.h>

int main()
{
    int value = 40;
    int *p = &value;
    TRACK_PTR(p);

    *p = *p + 8;
    TRACK_PTR(p);

    p = NULL;
    TRACK_PTR(p);

    int x = 10;
    int *q = &x;
    TRACK_PTR(q);

    printf("Done. Look at the steps in CS-MemViz!\n");

    return 0;
}