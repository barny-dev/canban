#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        puts("canband " CANBAN_VERSION);
        return 0;
    }
    fputs("canband: functionality is not yet implemented\n", stderr);
    return 1;
}
