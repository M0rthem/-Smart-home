#ifndef _TCP_BUFFER_H_
#define _TCP_BUFFER_H_

#include <netinet/in.h>

#define MAX_COUNT_MSG 10

enum
{
    MSG_ERR_FLAG = -1,
    MSG_ERR_CREATE = -2,
    MSG_ERR_DETACH = -3,
    MSG_ERR_GET = -4,
    MSG_ERR_BUF = -5,
    MSG_ERR_ADDR = -6,
};

typedef enum
{
    MSG_GET,    /* получение пакета другими ф-ями. */
    MSG_INIT,   /* только для listen. */
    MSG_CREATE, /* только для listen. */
} msg_buf_cmd_t;

int recvMsgBuf(int sfd, char *buf, struct sockaddr_in *l_addr, struct sockaddr_in *src, int timeval);
int msgBufferCtl(int sfd, char *buf, struct sockaddr_in *l_addr, struct sockaddr_in *src, msg_buf_cmd_t cmd);

#endif