#include <pthread.h>

#include <include/broadcast.h>

int main(int argc, char *argv[])
{
    if (argc != 2)
        return -1;

    pthread_t tid;
    pthread_create(&tid, NULL, send_data_server, (void *)argv[1]);
    pthread_join(tid, NULL);

    return 0;
}