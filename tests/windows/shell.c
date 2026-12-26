/* system(), environment inheritance and exit codes through the built-in command shell. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
    if (argc > 1) { printf("%s %s\n", argv[1], getenv("PS_FROM") ? getenv("PS_FROM") : "-"); return 4; }
    char cmd[700], line[64] = "";
    putenv("PS_FROM=parent");
    snprintf(cmd, sizeof cmd, "\"\"%s\" \"in quotes\" > ps_out.txt\"", argv[0]);
    fflush(stdout);
    if (system(cmd) != 4) return 1;
    FILE *f = fopen("ps_out.txt", "r");
    if (!f || !fgets(line, sizeof line, f) || strcmp(line, "in quotes parent\n")) { printf("got: %s\n", line); return 2; }
    fclose(f);
    if (system("del ps_out.txt && exit 7") != 7) return 3;
    if (system("echo %PS_FROM%> ps_out.txt && type ps_out.txt") != 0) return 4;
    remove("ps_out.txt");
    if (system("no_such_program") == 0) return 5;
    puts("all checks passed");
    return 0;
}
