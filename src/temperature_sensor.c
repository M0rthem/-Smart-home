#include "network_utils.h"
#include <sys/socket.h>
#include <netinet/ip.h>
#include <netinet/udp.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>         // Для nanosleep
#include <sys/time.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>

static int sock = -1;
static int log_fd = -1;
static struct sockaddr_in server_addr, bc_addr;
static volatile sig_atomic_t shutdown_flag = 0;

// Самописные конвертеры
static char float_buf[32];
char* float_to_str(double val) {
    int int_part = (int)val;
    int frac_part = (int)((val - int_part) * 10);
    char* ptr = float_buf;
    if (int_part == 0) *ptr++ = '0';
    else {
        char tmp[16];
        char* tptr = tmp;
        while (int_part > 0) {
            *tptr++ = (int_part % 10) + '0';
            int_part /= 10;
        }
        while (tptr > tmp) *ptr++ = *--tptr;
    }
    *ptr++ = '.';
    *ptr++ = frac_part + '0';
    *ptr = '\0';
    return float_buf;
}

static char long_buf[32];
char* long_to_str(long val) {
    char* ptr = long_buf;
    if (val == 0) *ptr++ = '0';
    else {
        char tmp[16];
        char* tptr = tmp;
        while (val > 0) {
            *tptr++ = (val % 10) + '0';
            val /= 10;
        }
        while (tptr > tmp) *ptr++ = *--tptr;
    }
    *ptr = '\0';
    return long_buf;
}

void log_message(const char* msg, size_t len) {
    if (log_fd != -1) {
        write(log_fd, msg, len);
        write(log_fd, "\n", 1);
    }
}

void sigint_handler(int sig) {
    (void)sig;  // Игнорируем предупреждение
    shutdown_flag = 1;
}

void build_json(char* buf, const char* cmd, double val, time_t ts) {
    const char* prefix = "{\"type\": \"TS\", \"cmd\": \"";
    const char* dev_prefix = "\", \"dev\": \"temp1\", \"val\": ";
    const char* ts_prefix = ", \"ts\": ";
    const char* suffix = "}";
    char* ptr = buf;
    memcpy(ptr, prefix, strlen(prefix)); ptr += strlen(prefix);
    memcpy(ptr, cmd, strlen(cmd)); ptr += strlen(cmd);
    memcpy(ptr, dev_prefix, strlen(dev_prefix)); ptr += strlen(dev_prefix);
    memcpy(ptr, float_to_str(val), strlen(float_to_str(val))); ptr += strlen(float_to_str(val));
    memcpy(ptr, ts_prefix, strlen(ts_prefix)); ptr += strlen(ts_prefix);
    memcpy(ptr, long_to_str(ts), strlen(long_to_str(ts))); ptr += strlen(long_to_str(ts));
    memcpy(ptr, suffix, strlen(suffix)); ptr += strlen(suffix);
    *ptr = '\0';
}

void send_disconnect() {
    char packet[BUFFER_SIZE];
    struct udphdr *udph = (struct udphdr *)packet;
    const char* disc_json = "{\"type\": \"TS\", \"cmd\": \"CC\"}";
    size_t data_len = strlen(disc_json);
    udph->source = htons(CLIENT_PORT);
    udph->dest = htons(SERVER_PORT);
    udph->len = htons(sizeof(struct udphdr) + data_len);
    udph->check = 0;
    memcpy(packet + sizeof(struct udphdr), disc_json, data_len);

    in_addr_t src_ip = inet_addr("127.0.0.1");
    in_addr_t dst_ip = server_addr.sin_addr.s_addr;
    udph->check = udp_checksum(packet, sizeof(struct udphdr) + data_len, src_ip, dst_ip);

    ssize_t sent = sendto(sock, packet, sizeof(struct udphdr) + data_len, 0, (struct sockaddr*)&server_addr, sizeof(server_addr));
    if (sent < 0) {
        const char* err = "Error sending disconnect";
        log_message(err, strlen(err));
    } else {
        const char* msg = "Sent disconnect";
        log_message(msg, strlen(msg));
    }
}

ssize_t send_udp_packet(const char* data, size_t data_len, struct sockaddr_in *dest_addr) {
    char packet[BUFFER_SIZE];
    struct udphdr *udph = (struct udphdr *)packet;
    udph->source = htons(CLIENT_PORT);
    udph->dest = htons(SERVER_PORT);
    udph->len = htons(sizeof(struct udphdr) + data_len);
    udph->check = 0;
    memcpy(packet + sizeof(struct udphdr), data, data_len);

    in_addr_t src_ip = inet_addr("127.0.0.1");
    in_addr_t dst_ip = dest_addr->sin_addr.s_addr;
    udph->check = udp_checksum(packet, sizeof(struct udphdr) + data_len, src_ip, dst_ip);

    return sendto(sock, packet, sizeof(struct udphdr) + data_len, 0, (struct sockaddr*)dest_addr, sizeof(*dest_addr));
}

int main() {
    srand(time(NULL));
    log_fd = open(LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (log_fd < 0) return 1;

    signal(SIGINT, sigint_handler);

    sock = socket(AF_INET, SOCK_RAW, IPPROTO_UDP);
    if (sock < 0) {
        const char* err = "Raw socket creation failed (run with sudo?)";
        log_message(err, strlen(err));
        close(log_fd);
        return 1;
    }

    int broadcast = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast));

    memset(&bc_addr, 0, sizeof(bc_addr));
    bc_addr.sin_family = AF_INET;
    bc_addr.sin_port = htons(SERVER_PORT);
    inet_pton(AF_INET, BROADCAST_ADDR, &bc_addr.sin_addr);

    const char* who_server = "{\"ask\": \"WHO S\"}";
    send_udp_packet(who_server, strlen(who_server), &bc_addr);
    log_message(who_server, strlen(who_server));

    struct timeval tv;
    tv.tv_sec = 15;
    tv.tv_usec = 0;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    char recv_buf[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);
    ssize_t recv_len = recvfrom(sock, recv_buf, BUFFER_SIZE, 0, (struct sockaddr*)&from_addr, &from_len);
    if (recv_len < 0) {
        const char* err = "No server found";
        log_message(err, strlen(err));
        close(sock);
        close(log_fd);
        return 1;
    }

    struct iphdr *iph = (struct iphdr *)recv_buf;
    size_t ip_len = iph->ihl * 4;
    if (ip_len > (size_t)recv_len) {
        const char* err = "Invalid IP header";
        log_message(err, strlen(err));
        close(sock);
        close(log_fd);
        return 1;
    }
    char *udp_data = recv_buf + ip_len + sizeof(struct udphdr);
    size_t data_len = recv_len - ip_len - sizeof(struct udphdr);
    udp_data[data_len] = '\0';

    if (strstr(udp_data, "\"ans\": \"Im S\"") == NULL) {
        const char* err = "Invalid server response";
        log_message(err, strlen(err));
        close(sock);
        close(log_fd);
        return 1;
    }

    server_addr = from_addr;
    const char* found = "Server found";
    log_message(found, strlen(found));

    tv.tv_sec = 0;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    while (!shutdown_flag) {
        double temp = TEMP_MIN + (double)rand() / RAND_MAX * (TEMP_MAX - TEMP_MIN);

        struct timespec ts_delay;
        ts_delay.tv_sec = 0;
        ts_delay.tv_nsec = SEND_DELAY_MS * 1000000L;
        nanosleep(&ts_delay, NULL);

        time_t now = time(NULL);
        char json_buf[BUFFER_SIZE];
        build_json(json_buf, "send", temp, now);

        log_message(json_buf, strlen(json_buf));
        ssize_t sent = send_udp_packet(json_buf, strlen(json_buf), &server_addr);
        if (sent < 0) {
            const char* err = "Send failed, retrying in 2 sec";
            log_message(err, strlen(err));
            sleep(RETRY_DELAY);
            continue;
        }

        sleep(1);
    }

    send_disconnect();
    close(sock);
    close(log_fd);
    return 0;
}