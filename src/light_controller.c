#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>

#include <include/broadcast.h>

static void sigint_handler()
{
    return;
}

int main()
{
    signal(SIGINT, sigint_handler);

    char sv[16];
    unsigned short port;

    if (recv_data_server(sv, &port))
        return -1;

    printf("%s:%u\n", sv, port);

    return 0;
}