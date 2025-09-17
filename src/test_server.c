#include "network_utils.h"
#include <sys/socket.h>
#include <netinet/ip.h>
#include <netinet/udp.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <string.h>

static int sock = -1;
static int log_fd = -1;
static volatile sig_atomic_t shutdown_flag = 0;

void log_message(const char *msg, size_t len)
{
    if (log_fd != -1)
    {
        write(log_fd, msg, len);
        write(log_fd, "\n", 1);
    }
}

void sigint_handler(int sig)
{
    (void)sig;
    shutdown_flag = 1;
}

ssize_t send_udp_packet(const char *data, size_t data_len, struct sockaddr_in *dest_addr)
{
    char packet[BUFFER_SIZE];
    struct udphdr *udph = (struct udphdr *)packet;
    udph->source = htons(SERVER_PORT);
    udph->dest = htons(CLIENT_PORT);
    udph->len = htons(sizeof(struct udphdr) + data_len);
    udph->check = 0;
    memcpy(packet + sizeof(struct udphdr), data, data_len);

    in_addr_t src_ip = inet_addr("0.0.0.0");
    in_addr_t dst_ip = dest_addr->sin_addr.s_addr;
    udph->check = udp_checksum(packet, sizeof(struct udphdr) + data_len, src_ip, dst_ip);

    return sendto(sock, packet, sizeof(struct udphdr) + data_len, 0, (struct sockaddr *)dest_addr, sizeof(*dest_addr));
}

int main()
{
    log_fd = open(SERVER_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (log_fd < 0)
        return 1;

    signal(SIGINT, sigint_handler);

    sock = socket(AF_INET, SOCK_RAW, IPPROTO_UDP);
    if (sock < 0)
    {
        close(log_fd);
        return 1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(SERVER_PORT);
    addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0)
    {
        const char *err = "Bind failed (sudo?)";
        log_message(err, strlen(err));
        close(sock);
        close(log_fd);
        return 1;
    }

    char buf[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    while (!shutdown_flag)
    {
        ssize_t recv_len = recvfrom(sock, buf, BUFFER_SIZE, 0, (struct sockaddr *)&from_addr, &from_len);
        if (recv_len < 0)
            continue;

        struct iphdr *iph = (struct iphdr *)buf;
        size_t ip_len = iph->ihl * 4;
        if (ip_len + sizeof(struct udphdr) > (size_t)recv_len)
            continue;

        struct udphdr *udph = (struct udphdr *)(buf + ip_len);
        if (ntohs(udph->dest) != SERVER_PORT)
            continue; // Фильтр по порту

        char *udp_data = buf + ip_len + sizeof(struct udphdr);
        size_t data_len = recv_len - ip_len - sizeof(struct udphdr);
        udp_data[data_len] = '\0';

        log_message(udp_data, data_len);

        if (strstr(udp_data, "\"ask\": \"WHO S\"") != NULL)
        {
            const char *response = "{\"ans\": \"Im S\"}";
            send_udp_packet(response, strlen(response), &from_addr);
            log_message(response, strlen(response));
        }
    }

    close(sock);
    close(log_fd);
    return 0;
}