#include "network_utils.h"
#include <sys/socket.h>
#include <netinet/ip.h>
#include <netinet/udp.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <sys/time.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>

static int sock = -1;                           // дескриптор сокета для UDP
static int log_fd = -1;                         // дескриптор для файла с логами
static struct sockaddr_in server_addr, bc_addr; // структуры для адреса сервера и адреса broadcast.
static volatile sig_atomic_t shutdown_flag = 0; // флаг SIGINT
static char device_name[32] = "temp1";          // Базовое название, при запуске без аргументов.

static char float_buf[32];

char *float_to_str(double val) // Преобразует float в строку.
{
    int int_part = (int)val;
    int frac_part = (int)((val - int_part) * 10);
    char *ptr = float_buf;
    if (int_part == 0)
        *ptr++ = '0';
    else
    {
        char tmp[16];
        char *tptr = tmp;
        while (int_part > 0)
        {
            *tptr++ = (int_part % 10) + '0';
            int_part /= 10;
        }
        while (tptr > tmp)
            *ptr++ = *--tptr;
    }
    *ptr++ = '.';
    *ptr++ = frac_part + '0';
    *ptr = '\0';
    return float_buf; // Используется в JSON пакете.
}

void log_message(const char *msg, size_t len) // Записывает сообщение в log-файл
{
    if (log_fd != -1)
    {
        write(log_fd, msg, len);
        write(log_fd, "\n", 1);
    }
}

void sigint_handler(int sig) // Устанавливает SIG флаг для завершения программы.
{
    (void)sig;
    shutdown_flag = 1;
}

void build_json(char *buf, const char *cmd, double val) // Формирует JSON пакет
{
    const char *prefix = "{\"type\": \"TS\", \"cmd\": \"";
    const char *dev_prefix = "\", \"dev\": \"";
    const char *val_prefix = "\", \"val\": ";
    const char *suffix = "}";
    char *ptr = buf;
    memcpy(ptr, prefix, strlen(prefix));
    ptr += strlen(prefix);
    memcpy(ptr, cmd, strlen(cmd));
    ptr += strlen(cmd);
    memcpy(ptr, dev_prefix, strlen(dev_prefix));
    ptr += strlen(dev_prefix);
    memcpy(ptr, device_name, strlen(device_name));
    ptr += strlen(device_name);
    memcpy(ptr, val_prefix, strlen(val_prefix));
    ptr += strlen(val_prefix);
    memcpy(ptr, float_to_str(val), strlen(float_to_str(val)));
    ptr += strlen(float_to_str(val));
    memcpy(ptr, suffix, strlen(suffix));
    ptr += strlen(suffix);
    *ptr = '\0';
}

ssize_t send_udp_packet(const char *data, size_t data_len, struct sockaddr_in *dest_addr) // Отправляет UDP-пакет
{
    // --- Формирование UDP-заголовка ---
    char packet[BUFFER_SIZE];
    struct udphdr *udph = (struct udphdr *)packet;
    udph->source = htons(CLIENT_PORT);
    udph->dest = htons(SERVER_PORT);
    udph->len = htons(sizeof(struct udphdr) + data_len);
    udph->check = 0;
    memcpy(packet + sizeof(struct udphdr), data, data_len);

    in_addr_t src_ip = inet_addr("0.0.0.0");
    in_addr_t dst_ip = dest_addr->sin_addr.s_addr;
    udph->check = udp_checksum(packet, sizeof(struct udphdr) + data_len, src_ip, dst_ip);
    // --- ---

    return sendto(sock, packet, sizeof(struct udphdr) + data_len, 0, (struct sockaddr *)dest_addr, sizeof(*dest_addr));
}

void send_disconnect() // Формирует CC пакет для оповещения о отключении от сервера
{
    char json_buf[BUFFER_SIZE];
    build_json(json_buf, "CC", 0.0);
    ssize_t sent = send_udp_packet(json_buf, strlen(json_buf), &server_addr);
    if (sent < 0)
    {
        const char *err = "Error sending disconnect";
        log_message(err, strlen(err));
    }
    else
    {
        log_message(json_buf, strlen(json_buf));
        const char *msg = "Sent disconnect";
        log_message(msg, strlen(msg));
    }
}

int find_server() // Поиск сервера по широковещательному каналу.
{
    const char *who_server = "{\"ask\": \"WHO S\"}";
    ssize_t sent = send_udp_packet(who_server, strlen(who_server), &bc_addr);
    if (sent < 0)
    {
        const char *err = "Broadcast send failed";
        log_message(err, strlen(err));
        return -1;
    }
    log_message(who_server, strlen(who_server));

    char recv_buf[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);
    ssize_t recv_len = recvfrom(sock, recv_buf, BUFFER_SIZE, 0, (struct sockaddr *)&from_addr, &from_len);
    if (recv_len < 0)
    {
        const char *err = "Recv failed";
        log_message(err, strlen(err));
        return -1;
    }

    struct iphdr *iph = (struct iphdr *)recv_buf; // IP Header
    size_t ip_len = iph->ihl * 4;
    if (ip_len + sizeof(struct udphdr) > (size_t)recv_len)
    {
        const char *err = "Invalid packet size";
        log_message(err, strlen(err));
        return -1;
    }

    struct udphdr *udph = (struct udphdr *)(recv_buf + ip_len); // UDP Header
    if (ntohs(udph->dest) != CLIENT_PORT || ntohs(udph->source) != SERVER_PORT)
    {
        const char *err = "Wrong dest/source port";
        log_message(err, strlen(err));
        return -1;
    }

    char *udp_data = recv_buf + ip_len + sizeof(struct udphdr);
    size_t data_len = recv_len - ip_len - sizeof(struct udphdr);
    udp_data[data_len] = '\0';

    if (strstr(udp_data, "\"ans\": \"Im S\"") == NULL) // Ожидаемый ответ не найден
    {
        const char *err = "Invalid server response";
        log_message(err, strlen(err));
        return -1;
    }

    server_addr = from_addr;
    const char *found = "Server found at";
    log_message(found, strlen(found));
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc > 1)
    {
        strncpy(device_name, argv[1], 31);
        device_name[31] = '\0';
    }

    srand(time(NULL)); // Настройка логирования, генератора СЧ,обработчика прерываний.
    log_fd = open(LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (log_fd < 0)
        return 1;

    signal(SIGINT, sigint_handler);

    sock = socket(AF_INET, SOCK_RAW, IPPROTO_UDP); // Создает сырой UDP сокет
    if (sock < 0)
    {
        const char *err = "Raw socket creation failed (run with sudo?)";
        log_message(err, strlen(err));
        close(log_fd);
        return 1;
    }

    // Привязка датчика к локальному адресу и порту
    struct sockaddr_in client_addr;
    memset(&client_addr, 0, sizeof(client_addr));
    client_addr.sin_family = AF_INET;          // local
    client_addr.sin_port = htons(CLIENT_PORT); // описан в сетевых утилитах
    client_addr.sin_addr.s_addr = INADDR_ANY;  // использует любой интерфейс
    if (bind(sock, (struct sockaddr *)&client_addr, sizeof(client_addr)) < 0)
    {
        const char *err = "Bind failed";
        log_message(err, strlen(err));
        close(sock);
        close(log_fd);
        return 1;
    }

    // настройка сокета для широковещательной передачи для отпарвки "WHO S"
    int broadcast = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast));

    memset(&bc_addr, 0, sizeof(bc_addr));
    bc_addr.sin_family = AF_INET;
    bc_addr.sin_port = htons(SERVER_PORT);
    inet_pton(AF_INET, BROADCAST_ADDR, &bc_addr.sin_addr);

    // Таймаут
    struct timeval tv;
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    // Поиск серевера
    while (find_server() < 0)
    {
        if (shutdown_flag)
            break;
        const char *retry = "Retrying server search in 2 sec";
        log_message(retry, strlen(retry));
        sleep(RETRY_DELAY);
    }

    if (shutdown_flag)
    {
        close(sock);
        close(log_fd);
        return 0;
    }

    // Снимает таймаут после нахождения сервера
    tv.tv_sec = 0;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    while (!shutdown_flag)
    {
        double temp = TEMP_MIN + (double)rand() / RAND_MAX * (TEMP_MAX - TEMP_MIN);

        struct timespec ts_delay;
        ts_delay.tv_sec = 0;
        ts_delay.tv_nsec = SEND_DELAY_MS * 1000000L;
        nanosleep(&ts_delay, NULL);

        char json_buf[BUFFER_SIZE];
        build_json(json_buf, "send", temp);

        log_message(json_buf, strlen(json_buf));
        ssize_t sent = send_udp_packet(json_buf, strlen(json_buf), &server_addr);
        if (sent < 0)
        {
            const char *err = "Send failed, retrying in 2 sec";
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