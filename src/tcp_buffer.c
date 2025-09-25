#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

#include <netinet/tcp.h>
#include <netinet/ip.h>

#include "tcp_buffer.h"
#include "packet.h"

struct msg_buffer
{
    char msg[MAX_COUNT_MSG][MTU];
    uint8_t flag_space[MAX_COUNT_MSG];
    pthread_mutex_t mutex[MAX_COUNT_MSG];
    pthread_mutex_t mutex_count;
    int count;
};

struct msg_thread_info
{
    int sfd;
    struct sockaddr_in *addr;
    struct msg_buffer *msg_buf;
};

static int getrand(int min, int max)
{
    return (double)rand() / (RAND_MAX + 1.0) * (max - min + min);
}

static int msgBufferSet(struct msg_buffer *msgb, char *buf, int size)
{
    if (msgb == NULL || buf == NULL)
        return -1;

    int flag_set = 0;

    for (int i = 0; i < MAX_COUNT_MSG && !flag_set; i++)
    {
        pthread_mutex_lock(&msgb->mutex[i]);
        if (msgb->flag_space[i] == 0)
        {
            memcpy(msgb->msg[i], buf, size);
            msgb->flag_space[i] = 1;
            flag_set = 1;
            pthread_mutex_lock(&msgb->mutex_count);
            msgb->count++;
            pthread_mutex_unlock(&msgb->mutex_count);
        }
        pthread_mutex_unlock(&msgb->mutex[i]);
    }
    if (!flag_set)
    {
        int index = getrand(0, MAX_COUNT_MSG);

        pthread_mutex_lock(&msgb->mutex[index]);
        memcpy(msgb->msg[index], buf, size);
        if (msgb->flag_space[index] == 0)
        {
            msgb->flag_space[index] = 1;
            pthread_mutex_lock(&msgb->mutex_count);
            msgb->count++;
            pthread_mutex_unlock(&msgb->mutex_count);
        }
        pthread_mutex_unlock(&msgb->mutex[index]);
    }
    return 0;
}

static void *msgBufferRecvPacket(void *data)
{
    if (data == NULL)
        return NULL;

    struct msg_thread_info *tinfo = (struct msg_thread_info *)data;
    struct packet_info_rcv pinfo_rcv;
    char buf[MTU] = {0};
    char *buf_data = (buf + IP_HLEN + TCP_HLEN);

    pinfo_rcv.l_addr = tinfo->addr;
    pinfo_rcv.packet = buf;
    pinfo_rcv.data.buf = NULL;
    pinfo_rcv.src = NULL;
    pinfo_rcv.data.size = MTU;

    while (1)
    {
        recvPacket(tinfo->sfd, &pinfo_rcv);
        msgBufferSet(tinfo->msg_buf, buf, IP_HLEN + TCP_HLEN + strlen(buf_data));
    }
    return NULL;
}

static int msgBufferInit(struct msg_buffer *msgb)
{
    for (int i = 0; i < MAX_COUNT_MSG; i++)
    {
        msgb->flag_space[i] = 0;
        pthread_mutex_init(&msgb->mutex[i], NULL);
    }
    pthread_mutex_init(&msgb->mutex_count, NULL);
    msgb->count = 0;
    return 0;
}

static int msgBufferGet(struct msg_buffer *msgb, char *buf, struct sockaddr_in *l_addr, struct sockaddr_in *src)
{
    struct iphdr *iph = NULL;
    struct tcphdr *tcph = NULL;
    char *data = NULL;

    int i = 0, flag_get = 0;
    for (; i < MAX_COUNT_MSG && !flag_get; i++)
    {
        pthread_mutex_lock(&msgb->mutex[i]);
        if (msgb->flag_space[i])
        {
            iph = (struct iphdr *)msgb->msg[i];
            tcph = (struct tcphdr *)(msgb->msg[i] + IP_HLEN);
            data = (msgb->msg[i] + IP_HLEN + TCP_HLEN);
            if (checkIph(iph, src, l_addr) == 0 && checkTcph(tcph, src, l_addr) == 0)
            {
                memcpy(buf, msgb->msg[i], IP_HLEN + TCP_HLEN + strlen(data));
                data = (buf + IP_HLEN + TCP_HLEN);
                msgb->flag_space[i] = 0;
                memset(msgb->msg[i], 0, IP_HLEN + TCP_HLEN + strlen(data));
                pthread_mutex_lock(&msgb->mutex_count);
                msgb->count--;
                pthread_mutex_unlock(&msgb->mutex_count);
                flag_get = 1;
            }
        }
        pthread_mutex_unlock(&msgb->mutex[i]);
    }
    return flag_get ? i : -1;
}

int recvMsgBuf(int sfd, char *buf, struct sockaddr_in *l_addr, struct sockaddr_in *src, int timeval)
{
    if (buf == NULL || l_addr == NULL)
        return -1;

    if (timeval == 0)
        timeval = -1;

    int flag_get = 0;

    for (int i = 0; i < timeval; i++)
    {
        int retval_msg_buf = msgBufferCtl(sfd, buf, l_addr, src, MSG_GET);
        if (retval_msg_buf == 0)
        {
            flag_get = 1;
            break;
        }
        else if (retval_msg_buf == MSG_ERR_GET)
            sleep(1);
        else
            return -1;
    }
    return flag_get - 1;
}

int msgBufferCtl(int sfd, char *buf, struct sockaddr_in *l_addr, struct sockaddr_in *src, msg_buf_cmd_t cmd)
{
    static struct msg_buffer msg_buf;
    static uint8_t flag_create = 0, flag_init = 0;

    struct msg_thread_info msg_tinfo;
    pthread_t tid;

    switch (cmd)
    {
    case MSG_GET:
        if (!flag_init || !flag_create)
            return MSG_ERR_FLAG;
        if (buf == NULL)
            return MSG_ERR_BUF;
        if (l_addr == NULL)
            return MSG_ERR_ADDR;
        if (msgBufferGet(&msg_buf, buf, l_addr, src) == -1)
            return MSG_ERR_GET;
        break;
    case MSG_INIT:
        if (flag_init)
            return MSG_ERR_FLAG;
        msgBufferInit(&msg_buf);
        flag_init = 1;
        break;
    case MSG_CREATE:
        if (flag_init == 0 || flag_create == 1)
            return MSG_ERR_FLAG;
        if (l_addr == NULL)
            return MSG_ERR_ADDR;
        msg_tinfo.sfd = sfd;
        msg_tinfo.addr = l_addr;
        msg_tinfo.msg_buf = &msg_buf;
        if (pthread_create(&tid, NULL, msgBufferRecvPacket, &msg_tinfo) == -1)
            return MSG_ERR_CREATE;
        if (pthread_detach(tid) == -1)
            return MSG_ERR_DETACH;
        flag_create = 1;
        break;
    default:
        break;
    }
    return 0;
}