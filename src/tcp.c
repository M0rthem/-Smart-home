#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <arpa/inet.h>

#include "tcp_buffer.h"
#include "packet.h"
#include "tcp.h"

#define handle_error(msg)                       \
    do                                          \
    {                                           \
        write(STDERR_FILENO, msg, strlen(msg)); \
        return -1;                              \
    } while (0)

static int flag_listen = 0;
static pthread_mutex_t mutex_send = PTHREAD_MUTEX_INITIALIZER;

static int
setTcpHdrInfo(struct tcp_header_info *thinfo, uint16_t sport, uint16_t dport, uint32_t seq, uint32_t ack, uint8_t flags)
{
    if (thinfo == NULL)
        return -1;
    thinfo->src_port = sport;
    thinfo->dst_port = dport;
    thinfo->seq = seq;
    thinfo->ack = ack;
    thinfo->flags = flags;
    return 0;
}

static int setIpHdrInfo(struct ip_header_info *ipinfo, uint16_t tlen, uint16_t id, uint32_t saddr, uint32_t daddr)
{
    if (ipinfo == NULL)
        return -1;
    ipinfo->total_len = tlen;
    ipinfo->id = id;
    ipinfo->saddr = saddr;
    ipinfo->daddr = daddr;
    return 0;
}

int tcpListen(int sfd, struct sockaddr_in *l_addr)
{
    if (l_addr == NULL)
        handle_error("tcpListen: argument is NULL\n");

    msgBufferCtl(sfd, NULL, NULL, NULL, MSG_INIT);
    if (msgBufferCtl(sfd, NULL, l_addr, NULL, MSG_CREATE) == -1)
        handle_error("tcpListen: msgBufferCtl (MSG_CREATE)\n");
    flag_listen = 1;
    return 0;
}

int tcpConnect(int sfd, struct sockaddr_in *l_addr, struct sockaddr_in *dest)
{
    if (l_addr == NULL || dest == NULL)
        handle_error("tcpConnect: arguments is NULL\n");

    struct packet_info_snd pinfo_s;
    struct packet_info_rcv pinfo_r;
    struct tcp_header_info tcp_hinfo;
    struct ip_header_info ip_hinfo;

    setTcpHdrInfo(&tcp_hinfo, l_addr->sin_port, dest->sin_port, 0, 0, TCP_SYN);
    setIpHdrInfo(&ip_hinfo, TCP_HLEN + IP_HLEN, 8547, l_addr->sin_addr.s_addr, dest->sin_addr.s_addr);
    pinfo_s.data.buf = NULL;
    pinfo_s.data.size = 0;
    pinfo_s.src = l_addr;
    pinfo_s.dest = dest;
    pinfo_s.th_info = &tcp_hinfo;
    pinfo_s.iph_info = &ip_hinfo;
    pinfo_r.packet = NULL;
    pinfo_r.data.buf = NULL;
    pinfo_r.src = dest;
    pinfo_r.l_addr = l_addr;

    if (sendPacket(sfd, &pinfo_s) == -1)
        handle_error("tcpConnect: sendPacket\n");
    if (recvPacket(sfd, &pinfo_r) == -1)
        handle_error("tcpConnect: recvPacket\n");
    tcp_hinfo.flags = TCP_ACK;
    tcp_hinfo.seq = tcp_hinfo.ack = 1;
    if (sendPacket(sfd, &pinfo_s) == -1)
        handle_error("tcpConnect: sendPacket\n");
    return 0;
}

int tcpAccept(int sfd, struct sockaddr_in *l_addr, struct sockaddr_in *result)
{
    if (l_addr == NULL || result == NULL)
        handle_error("tcpAccept: arguments is NULL\n");
    if (flag_listen == 0)
        handle_error("tcpAccept: listen is not init\n");

    struct packet_info_snd pinfo_s;
    struct tcp_header_info tcp_hinfo;
    struct ip_header_info ip_hinfo;
    struct sockaddr_in cl;
    struct iphdr *iph = NULL;
    struct tcphdr *tcph = NULL;
    char buf[MTU];

    if (recvMsgBuf(sfd, buf, l_addr, NULL, 10) == -1)
        return -1;

    iph = (struct iphdr *)buf;
    tcph = (struct tcphdr *)(buf + IP_HLEN);
    memset(&cl, 0, sizeof(struct sockaddr_in));
    cl.sin_addr.s_addr = iph->saddr;
    cl.sin_family = AF_INET;
    cl.sin_port = tcph->th_sport;
    setTcpHdrInfo(&tcp_hinfo, l_addr->sin_port, tcph->th_sport, 0, 1, TCP_SYN | TCP_ACK);
    setIpHdrInfo(&ip_hinfo, TCP_HLEN + IP_HLEN, 8548, l_addr->sin_addr.s_addr, iph->saddr);
    pinfo_s.data.buf = NULL;
    pinfo_s.data.size = 0;
    pinfo_s.src = l_addr;
    pinfo_s.dest = &cl;
    pinfo_s.th_info = &tcp_hinfo;
    pinfo_s.iph_info = &ip_hinfo;

    pthread_mutex_lock(&mutex_send);
    int retval_send = sendPacket(sfd, &pinfo_s);
    pthread_mutex_unlock(&mutex_send);
    if (retval_send == -1)
        handle_error("tcpAccept: sendPacket\n");
    if (recvMsgBuf(sfd, buf, l_addr, &cl, 10) == -1)
        return -1;
    memcpy(result, &cl, sizeof(struct sockaddr_in));
    return 0;
}

int tcpSend(int sfd, char *buf, size_t size, struct sockaddr_in *l_addr, struct sockaddr_in *dest, msg_type_t t)
{
    if (l_addr == NULL || dest == NULL)
        handle_error("tcpSend: arguments is NULL\n");

    struct packet_info_snd pinfo_s;
    struct packet_info_rcv pinfo_r;
    struct tcp_header_info tcp_hinfo;
    struct ip_header_info ip_hinfo;
    int tot_len = TCP_HLEN + IP_HLEN + (size > DATA_LEN ? DATA_LEN : size);
    uint8_t flags;

    switch (t)
    {
    case MSG:
        flags = TCP_ACK | TCP_PSH;
        break;
    default:
        flags = TCP_FIN;
    }
    setTcpHdrInfo(&tcp_hinfo, l_addr->sin_port, dest->sin_port, 0, 0, flags);
    setIpHdrInfo(&ip_hinfo, tot_len, 8450, l_addr->sin_addr.s_addr, dest->sin_addr.s_addr);
    pinfo_s.data.size = size;
    pinfo_s.data.buf = buf;
    pinfo_s.src = l_addr;
    pinfo_s.dest = dest;
    pinfo_s.th_info = &tcp_hinfo;
    pinfo_s.iph_info = &ip_hinfo;

    pthread_mutex_lock(&mutex_send);
    int retval_send = sendPacket(sfd, &pinfo_s);
    pthread_mutex_unlock(&mutex_send);
    if (retval_send == -1)
        handle_error("tcpSend: sendPacket\n");

    if (flag_listen)
    {
        char packet[MTU];
        if (recvMsgBuf(sfd, packet, l_addr, dest, 10) == -1)
            return -1;
    }
    else
    {
        pinfo_r.packet = NULL;
        pinfo_r.src = dest;
        pinfo_r.l_addr = l_addr;
        pinfo_r.data.buf = buf;
        pinfo_r.data.size = size;
        if (recvPacket(sfd, &pinfo_r) == -1)
            handle_error("tcpSend: recvPacket\n");
    }
    return 0;
}

int tcpRecv(int sfd, char *buf, size_t size, struct sockaddr_in *l_addr, struct sockaddr_in *src)
{
    if (buf == NULL || l_addr == NULL || src == NULL)
        handle_error("tcpRecv: arguments is NULL\n");

    struct packet_info_snd pinfo_s;
    struct packet_info_rcv pinfo_r;
    struct tcp_header_info tcp_hinfo;
    struct ip_header_info ip_hinfo;
    struct tcphdr *tcph = NULL;
    char *data = NULL;
    char packet[MTU];
    int tot_len = TCP_HLEN + IP_HLEN;

    if (flag_listen)
    {
        if (recvMsgBuf(sfd, packet, l_addr, src, 10) == -1)
            return -1;
        tcph = (struct tcphdr *)(packet + IP_HLEN);
        data = packet + IP_HLEN + TCP_HLEN;
        pinfo_r.flags = tcph->th_flags;
        memcpy(buf, data, size);
    }
    else
    {
        pinfo_r.packet = NULL;
        pinfo_r.data.buf = buf;
        pinfo_r.data.size = size;
        pinfo_r.src = src;
        pinfo_r.l_addr = l_addr;
        if (recvPacket(sfd, &pinfo_r) == -1)
            handle_error("tcpRecv: recvPacket\n");
    }
    switch (pinfo_r.flags)
    {
    case (TCP_ACK | TCP_PSH):
        tcp_hinfo.flags = TCP_ACK | TCP_PSH;
        break;
    case (TCP_FIN):
        tcp_hinfo.flags = TCP_ACK;
        break;
    default:
        tcp_hinfo.flags = TCP_RST;
    }
    setTcpHdrInfo(&tcp_hinfo, l_addr->sin_port, src->sin_port, 0, 0, tcp_hinfo.flags);
    setIpHdrInfo(&ip_hinfo, tot_len, 8451, l_addr->sin_addr.s_addr, src->sin_addr.s_addr);
    pinfo_s.data.size = 0;
    pinfo_s.data.buf = NULL;
    pinfo_s.src = l_addr;
    pinfo_s.dest = src;
    pinfo_s.th_info = &tcp_hinfo;
    pinfo_s.iph_info = &ip_hinfo;

    pthread_mutex_lock(&mutex_send);
    int retval_send = sendPacket(sfd, &pinfo_s);
    pthread_mutex_unlock(&mutex_send);
    if (retval_send == -1)
        handle_error("tcpRecv: sendPacket\n");
    return 0;
}
