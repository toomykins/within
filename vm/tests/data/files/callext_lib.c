#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static char buf[4096];
char* echo(int argc, char** argv) {
    int n = snprintf(buf, sizeof buf, "argc=%d argv%s", argc, argv ? "!=NULL" : "==NULL");
    for (int i = 0; i < argc; i++) n += snprintf(buf + n, sizeof buf - n, "|%s", argv[i]);
    return buf;
}
char* retnull(int argc, char** argv) { return NULL; }
char* retlatin(int argc, char** argv) {
    static char b[] = {0x41, (char)0xE9, (char)0xC3, (char)0xA9, 0x42, 0};
    return b;
}
char* counter(int argc, char** argv) {
    static int c;
    snprintf(buf, sizeof buf, "c=%d", ++c);
    return buf;
}
char* whoami(int argc, char** argv) { return WHO; }
