#ifndef _BROADCAST_H_
#define _BROADCAST_H_

#include <inttypes.h>

struct brd_thread_info
{
    char *addr;
    uint16_t port;
};

int recvDataServer(char *sv_addr, uint16_t *sv_port);
void *sendDataServer(void *data);

#endif