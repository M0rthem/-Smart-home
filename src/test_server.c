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

struct device // Хранит данные о датчике: сетевой адрес, последнюю температуру, время обновления, статус.
{
    char name[32];
    struct sockaddr_in addr;
    double last_val;
    time_t last_ts;
    int active;
};

static struct device devices[MAX_DEVICES] = {0}; // подключенные датчики температуры
static int sock = -1;
static int log_fd = -1;
static volatile sig_atomic_t shutdown_flag = 0;
static time_t last_print = 0; // время последнего вывода устройства

static int show_output = 0; // флаги для опции -s
static int header_printed = 0;

// TODO - убрать функции опционального вывода в отдельный файл. Или прото убрать их.

static char int_buf[16];
char *int_to_str(int num) // формирует строку из int. Используется для форматирования времени.
{
    char *ptr = int_buf;
    if (num == 0)
        *ptr++ = '0';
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

static char double_buf[16];
char *double_to_str(double val) // Форматирует double в строку. Необходимо для температуры.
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

static char time_buf[9];
char *time_to_str(time_t t) // форматирует время в строку.
{
    struct tm *tm_info = localtime(&t);
    char *ptr = time_buf;
    int hour = tm_info->tm_hour;
    int min = tm_info->tm_min;
    int sec = tm_info->tm_sec;
    memcpy(ptr, int_to_str(hour), strlen(int_to_str(hour)));
    ptr += strlen(int_to_str(hour));
    *ptr++ = ':';
    memcpy(ptr, int_to_str(min), strlen(int_to_str(min)));
    ptr += strlen(int_to_str(min));
    *ptr++ = ':';
    memcpy(ptr, int_to_str(sec), strlen(int_to_str(sec)));
    ptr += strlen(int_to_str(sec));
    *ptr = '\0';
    return time_buf;
}

void log_message(const char *msg, size_t len) // Записывает сообщения в log-файл.
{
    if (log_fd != -1)
    {
        write(log_fd, msg, len);
        write(log_fd, "\n", 1);
    }
}

void print_device_status(int changed) // Вывод подключенных устройств при опции -s. Работает раз в 5 секунд.
{
    if (!show_output)
        return;
    time_t now = time(NULL);
    if (now - last_print < 5 && !changed)
        return;

    int has_active = 0;
    for (int i = 0; i < MAX_DEVICES; i++)
    {
        if (devices[i].active)
        {
            has_active = 1;
            break;
        }
    }

    if (!header_printed || changed)
    {
        const char *header = "Device    Status    Temp    Time\n";
        write(STDOUT_FILENO, header, strlen(header));
        header_printed = 1;
    }

    if (has_active)
    {
        for (int i = 0; i < MAX_DEVICES; i++)
        {
            if (devices[i].active)
            {
                char line[128];
                char *ptr = line;
                size_t name_len = strlen(devices[i].name);
                memcpy(ptr, devices[i].name, name_len);
                ptr += name_len;
                for (size_t j = name_len; j < 10; j++)
                    *ptr++ = ' ';
                const char *status = "active  ";
                memcpy(ptr, status, 8);
                ptr += 8;
                for (size_t j = 0; j < 2; j++)
                    *ptr++ = ' ';
                char *temp_str = double_to_str(devices[i].last_val);
                size_t temp_len = strlen(temp_str);
                memcpy(ptr, temp_str, temp_len);
                ptr += temp_len;
                for (size_t j = temp_len; j < 5; j++)
                    *ptr++ = ' ';
                *ptr++ = ' '; // Добавлен пробел между Temp и Time
                char *time_str = time_to_str(devices[i].last_ts);
                memcpy(ptr, time_str, strlen(time_str));
                ptr += strlen(time_str);
                *ptr++ = '\n';
                write(STDOUT_FILENO, line, ptr - line);
            }
        }
    }
    else if (changed)
    {
        const char *no_devices = "No active devices\n";
        write(STDOUT_FILENO, no_devices, strlen(no_devices));
    }

    last_print = now;
}

void sigint_handler(int sig) // обработчик SIG
{
    (void)sig;
    shutdown_flag = 1;
}

// Отправляет UDP пакет
ssize_t send_udp_packet(const char *data, size_t data_len, struct sockaddr_in *dest_addr)
{
    char packet[BUFFER_SIZE];
    struct udphdr *udph = (struct udphdr *)packet;
    udph->source = htons(SERVER_PORT); // Меняет местами Source и Dest (в сравнении с версией клиента)
    udph->dest = htons(CLIENT_PORT);
    udph->len = htons(sizeof(struct udphdr) + data_len);
    udph->check = 0;
    memcpy(packet + sizeof(struct udphdr), data, data_len);
    in_addr_t src_ip = inet_addr("0.0.0.0");
    in_addr_t dst_ip = dest_addr->sin_addr.s_addr;
    udph->check = udp_checksum(packet, sizeof(struct udphdr) + data_len, src_ip, dst_ip);
    return sendto(sock, packet, sizeof(struct udphdr) + data_len, 0, (struct sockaddr *)dest_addr, sizeof(*dest_addr));
    // Формально можно заменить общей реализацией.
}

// Обновляет данные устройства на основе входящего JSON от клиента.
int update_device(const char *json, struct sockaddr_in *from_addr)
{
    if (parse((char *)json) != 0) // проверка валидности пакета через jparce.
    {
        const char *err = "Parse failed";
        log_message(err, strlen(err));
        return -1;
    }

    char type[4], cmd[8], dev[32], val_str[16];
    jGetVal((char *)json, "type", type);
    jGetVal((char *)json, "cmd", cmd);
    jGetVal((char *)json, "dev", dev);
    jGetVal((char *)json, "val", val_str);

    if (strcmp(type, "TS") != 0) // Проверка типа - НЕОБХОДИМО ИЗМЕНИТЬ ДЛЯ КОНТРОЛЛЕРА СВЕТА
        return -1;               // Вернет ошибку для не Temperature Sensor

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
        return -1;

    int was_active = devices[index].active;
    strncpy(devices[index].name, dev, 31);
    devices[index].addr = *from_addr;
    devices[index].last_val = val;
    devices[index].last_ts = time(NULL);

    // ищет или создает запись для устройства dev.
    if (strcmp(cmd, "send") == 0)
    {
        devices[index].active = 1;
    }
    else if (strcmp(cmd, "CC") == 0) // обработка сигнала CC - отключения.
    {
        devices[index].active = 0;
        if (was_active)
        {
            char msg[64];
            char *ptr = msg;
            memcpy(ptr, "Device ", 7);
            ptr += 7;
            memcpy(ptr, dev, strlen(dev));
            ptr += strlen(dev);
            memcpy(ptr, " disconnected\n", 14);
            ptr += 14;
            write(STDOUT_FILENO, msg, ptr - msg);
        }
    }

    return 0;
}

int main(int argc, char *argv[])
{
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

    sock = socket(AF_INET, SOCK_RAW, IPPROTO_UDP); // Создаем и привязываем RAW-UDP сокет.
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

    // --- Главный цикл ---
    char buf[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    while (!shutdown_flag) // Цикл приема и обработки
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

        char *udp_data = buf + ip_len + sizeof(struct udphdr); // извлекаем JSON-payload
        size_t data_len = recv_len - ip_len - sizeof(struct udphdr);
        udp_data[data_len] = '\0';

        log_message(udp_data, data_len);

        if (strstr(udp_data, "\"ask\": \"WHO S\"") != NULL) // Обработка broadcast-запроса.
        {
            const char *response = "{\"ans\": \"Im S\"}";
            send_udp_packet(response, strlen(response), &from_addr);
            log_message(response, strlen(response));
        }
        else // Если пакет не запрос, вызывает update_device для обработки JSON.
        {
            int changed = 0;
            if (update_device(udp_data, &from_addr) == 0)
            {
                time_t now = time(NULL);
                for (int i = 0; i < MAX_DEVICES; i++)
                {
                    if (devices[i].active && (now - devices[i].last_ts > 10)) // Проверяет неактивные устройства (10с), деактивирует их.
                    {
                        devices[i].active = 0;
                        changed = 1;
                    }
                }
            }
            print_device_status(changed);
        }
    }

    close(sock);
    close(log_fd);
    return 0;
}