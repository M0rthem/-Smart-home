#include "network_utils.h"
#include "jparce.h"
#include <sys/socket.h>
#include <netinet/ip.h>
#include <netinet/udp.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>

#define MAX_DEVICES 5

struct device
{
    char name[32];
    struct sockaddr_in addr;
    double last_val;
    time_t last_ts;
    int active;
};

static struct device devices[MAX_DEVICES] = {0};
static int sock = -1;
static int log_fd = -1;
static volatile sig_atomic_t shutdown_flag = 0;
static time_t last_print = 0;
static int show_output = 0;

// Самописная функция для конвертации int в строку
static char int_buf[16];
char *int_to_str(int num)
{
    char *ptr = int_buf;
    if (num == 0)
    {
        *ptr++ = '0';
    }
    else
    {
        char tmp[16];
        char *tptr = tmp;
        while (num > 0)
        {
            *tptr++ = (num % 10) + '0';
            num /= 10;
        }
        while (tptr > tmp)
            *ptr++ = *--tptr;
    }
    *ptr = '\0';
    return int_buf;
}

// Самописная функция для конвертации double в строку (d.d)
static char double_buf[16];
char *double_to_str(double val)
{
    int int_part = (int)val;
    int frac_part = (int)((val - int_part) * 10);
    char *ptr = double_buf;
    char *int_str = int_to_str(int_part);
    memcpy(ptr, int_str, strlen(int_str));
    ptr += strlen(int_str);
    *ptr++ = '.';
    *ptr++ = frac_part + '0';
    *ptr = '\0';
    return double_buf;
}

void log_message(const char *msg, size_t len)
{
    if (log_fd != -1)
    {
        write(log_fd, msg, len);
        write(log_fd, "\n", 1);
    }
}

void print_device_status()
{
    if (!show_output)
        return;
    time_t now = time(NULL);
    if (now - last_print < 5)
        return;

    int has_devices = 0;
    for (int i = 0; i < MAX_DEVICES; i++)
    {
        if (devices[i].last_ts > 0)
        {
            has_devices = 1;
            break;
        }
    }

    if (has_devices)
    {
        const char *header = "Device    Status    Temp\n";
        write(STDOUT_FILENO, header, strlen(header));

        for (int i = 0; i < MAX_DEVICES; i++)
        {
            if (devices[i].last_ts > 0)
            {
                char line[128];
                char *ptr = line;

                // Device (10 символов + пробелы)
                size_t name_len = strlen(devices[i].name);
                memcpy(ptr, devices[i].name, name_len);
                ptr += name_len;
                for (size_t j = name_len; j < 10; j++)
                    *ptr++ = ' ';

                // Status (8 символов + пробелы)
                const char *status = devices[i].active ? "active  " : "inactive";
                memcpy(ptr, status, 8);
                ptr += 8;
                for (size_t j = 0; j < 2; j++)
                    *ptr++ = ' ';

                // Temp (5 символов + \n)
                char *temp_str = double_to_str(devices[i].last_val);
                size_t temp_len = strlen(temp_str);
                memcpy(ptr, temp_str, temp_len);
                ptr += temp_len;
                for (size_t j = temp_len; j < 5; j++)
                    *ptr++ = ' ';
                *ptr++ = '\n';

                write(STDOUT_FILENO, line, ptr - line);
            }
        }
    }
    else
    {
        const char *no_devices = "No devices connected\n";
        write(STDOUT_FILENO, no_devices, strlen(no_devices));
    }

    last_print = now;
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

int update_device(const char *json, struct sockaddr_in *from_addr)
{
    if (parse((char *)json) != 0)
    {
        const char *err = "Parse failed";
        log_message(err, strlen(err));
        return -1; // Invalid JSON
    }

    char type[4], cmd[8], dev[32], val_str[16];
    jGetVal((char *)json, "type", type);
    jGetVal((char *)json, "cmd", cmd);
    jGetVal((char *)json, "dev", dev);
    jGetVal((char *)json, "val", val_str);

    if (strcmp(type, "TS") != 0)
        return -1;

    double val = atof(val_str);

    int index = -1;
    for (int i = 0; i < MAX_DEVICES; i++)
    {
        if (strcmp(devices[i].name, dev) == 0)
        {
            index = i;
            break;
        }
        if (devices[i].active == 0 && index == -1)
            index = i;
    }

    if (index == -1)
        return -1; // Нет места

    strncpy(devices[index].name, dev, 31);
    devices[index].addr = *from_addr;
    devices[index].last_val = val;
    devices[index].last_ts = time(NULL);

    if (strcmp(cmd, "send") == 0)
    {
        devices[index].active = 1;
    }
    else if (strcmp(cmd, "CC") == 0)
    {
        devices[index].active = 0;
    }

    return 0;
}

int main(int argc, char *argv[])
{
    // Проверка флага -s
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-s") == 0)
        {
            show_output = 1;
            break;
        }
    }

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
        if (ntohs(udph->dest) != SERVER_PORT || ntohs(udph->source) != CLIENT_PORT)
            continue;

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
        else
        {
            update_device(udp_data, &from_addr); // Обновляем устройства
        }

        // Проверяем таймауты
        time_t now = time(NULL);
        int changed = 0;
        for (int i = 0; i < MAX_DEVICES; i++)
        {
            if (devices[i].active && (now - devices[i].last_ts > 10))
            {
                devices[i].active = 0;
                changed = 1;
            }
        }
        if (changed)
            print_device_status(); // Обновляем при таймауте
        print_device_status();     // Выводим статус каждые 5 сек
    }

    close(sock);
    close(log_fd);
    return 0;
}