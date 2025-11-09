#include <stdlib.h>
#include <stdio.h>

int num_to_str_len(int i) {
    if (i >= 0 && i <= 9) return 2;
    else return 1+num_to_str_len(i/10);
}

char* num_to_str(int n) {
    int len = num_to_str_len(n);
    char* str = malloc(len*sizeof(char));
    if (str == NULL) return NULL;
    sprintf(str, "%d", n);
    str[len-1] = '\0';
    return str;
}