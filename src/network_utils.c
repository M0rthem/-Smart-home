#include "network_utils.h"
#include <string.h>

// Стандартная КС для блока данных
unsigned short checksum(const void *data, int len)
{
    const unsigned short *buf = data;
    unsigned long sum = 0;
    while (len > 1)
    {
        sum += *buf++;
        len -= 2;
    }
    if (len == 1)
        sum += *(unsigned char *)buf;
    sum = (sum >> 16) + (sum & 0xFFFF);
    sum += (sum >> 16);
    return ~sum;
}

// КС для UDP и псевдо-заголовков
unsigned short udp_checksum(const char *packet, size_t udp_len, in_addr_t src_ip, in_addr_t dst_ip)
{
    struct pseudo_header
    {
        in_addr_t src;
        in_addr_t dst;
        uint8_t zero;
        uint8_t proto;
        uint16_t udp_len;
    } psh;
    psh.src = src_ip;
    psh.dst = dst_ip;
    psh.zero = 0;
    psh.proto = IPPROTO_UDP;
    psh.udp_len = htons(udp_len);

    char pseudo_buf[BUFFER_SIZE]; // хранит псевдозаголовок psh и payload.
    memcpy(pseudo_buf, &psh, sizeof(psh));
    memcpy(pseudo_buf + sizeof(psh), packet, udp_len);

    return checksum(pseudo_buf, sizeof(psh) + udp_len);
}