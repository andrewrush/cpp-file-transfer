#include "progress.h"
#include <stdio.h>

void print_progress(long long transferred, long long total) {
    if (total <= 0) {
        printf("\rProgress: [Unknown size] %lld bytes transferred", transferred);
    } else {
        int percent = (int)((transferred * 100) / total);
        printf("\rProgress: %3d%% [%lld/%lld bytes]", percent, transferred, total);
    }
    fflush(stdout);
    if (transferred >= total && total > 0) printf("\n");
}
