#include <arpa/inet.h>
#include <broadcast.h>
#include <fcntl.h>
#include <jparce.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <tcp.h>
#include <time.h>
#include <unistd.h>

#include "encrypt.h"

#define DATA_SIZE 436
#define TOKEN_JSON_SIZE 32
#define BUF_SIZE 16

#define handle_error(msg)                       \
    do                                          \
    {                                           \
        write(STDERR_FILENO, msg, strlen(msg)); \
        return -1;                              \
    } while (0)

#define print_message(msg) write(STDOUT_FILENO, msg, strlen(msg))

typedef enum
{
    LIGHT_ON,
    LIGHT_OFF,
    LIGHT_ACCIDENT,
} state_light_t;

static int sock_fd;
static struct sockaddr_in local_addr, server_addr;
static int flag_init = 0;

static int buildJson(char *dest, const char *cmd, const char *dev,
                     const char *state)
{
    if (dest == NULL || cmd == NULL || (dev != NULL && state != NULL))
        return -1;
    strcpy(dest, "{\"type\": \"LC\", \"cmd\": \"");
    strcat(dest, cmd);
    strcat(dest, "\"");

    if (dev != NULL)
    {
        strcat(dest, ", \"dev\": \"");
        strcat(dest, dev);
        strcat(dest, "\"");
    }
    if (state != NULL)
    {
        strcat(dest, ", \"status\": \"ok\", \"new_state\": ");
        strcat(dest, state);
    }
    strcat(dest, "}");
    return 0;
}

static void sigintHandler(int sig __attribute__((unused)))
{
    print_message("\nLight controller: exit.\n");

    char data[50];

    if (flag_init)
    {
        buildJson(data, "CC", NULL, NULL);
        char encr_data[DATA_SIZE];
        Encrypt(data, strlen(data), encr_data, DATA_SIZE);
        tcpSend(sock_fd, encr_data, strlen(encr_data), &local_addr,
                &server_addr, EXIT);
    }
    exit(EXIT_SUCCESS);
}

static int setStateLight(long id, state_light_t state, uint32_t *result)
{
    static uint32_t light = 0;

    switch (state)
    {
        case LIGHT_ACCIDENT:
            light = 0;
            break;
        case LIGHT_ON:
        case LIGHT_OFF:
            if (id < 0 || id > 31) break;
            switch (state)
            {
                case LIGHT_ON:
                    light |= (1 << id);
                    break;
                default:
                    light &= ~(1 << id);
            }
    }
    *result = light;
    return 0;
}

static int createRawSocket()
{
    int sfd;
    int one = 1;

    if ((sfd = socket(AF_INET, SOCK_RAW, IPPROTO_TCP)) == -1) return -1;
    if (setsockopt(sfd, IPPROTO_IP, IP_HDRINCL, &one, sizeof(one)) == -1)
        return -1;
    int flags = fcntl(sfd, F_GETFL);
    if (fcntl(sfd, F_SETFL, flags | O_NONBLOCK) == -1) return -1;
    return sfd;
}

static int fillSockaddrIn(struct sockaddr_in *sin, const char *addr,
                          uint16_t port)
{
    if (sin == NULL || addr == NULL) return -1;

    memset(sin, 0, sizeof(struct sockaddr_in));
    sin->sin_port = htons(port);

    if (inet_pton(AF_INET, addr, &sin->sin_addr) <= 0) return -1;

    sin->sin_family = AF_INET;
    return 0;
}

static int handlerLightController(int sfd, char *data,
                                  struct sockaddr_in *l_addr,
                                  struct sockaddr_in *sv)
{
    char value[TOKEN_JSON_SIZE];
    char number[BUF_SIZE];
    uint32_t state_light;
    int retval;

    while (1)
    {
        int len_buf = 0;
        while ((retval = tcpRecv(sfd, data, DATA_SIZE, l_addr, sv, &len_buf)) <
               0)
        {
            if (retval == TCP_EAGAIN)
                continue;
            else
                handle_error("Light controller: tcpRecv.\n");
        }
        char json[DATA_SIZE];
        if (Decrypt(data, len_buf, json, sizeof json))
            handle_error("Light controller: cannat decrypt masg");
        if (jGetVal(json, "cmd", value) == -1)
            handle_error(
                "Light controller: jGetVal error (handlerLightController).\n");

        print_message("get data from server: ");
        print_message(json);
        print_message("\n");

        if (strcmp(value, "accident") == 0)
        {
            setStateLight(0, LIGHT_ACCIDENT, &state_light);
            sprintf(number, "%u", state_light);
            buildJson(json, "send", NULL, number);
        }
        else if (strcmp(value, "CC") == 0)
        {
            break;
        }
        else if (strcmp(value, "set_light") == 0)
        {
            long id;
            state_light_t state;

            jGetVal(json, "id", value);
            id = strtol(value, NULL, 10);
            jGetVal(json, "state", value);
            if (strcmp(value, "on") == 0)
                state = LIGHT_ON;
            else
                state = LIGHT_OFF;
            setStateLight(id, state, &state_light);
            sprintf(number, "%u", state_light);
            buildJson(json, "send", NULL, number);
        }
        else
        {
            buildJson(json, "CC", NULL, NULL);
            char encr_data[DATA_SIZE];
            if (Encrypt(json, strlen(json), encr_data, DATA_SIZE))
                handle_error("cannot encr msg");
            tcpSend(sfd, encr_data, strlen(encr_data), l_addr, sv, EXIT);
            handle_error("Light controller: recv unknown command.\n");
        }

        if (parse(json) == -1)
            handle_error("Light controller: error parse json for send data.\n");
        print_message("send: ");
        print_message(json);
        print_message("\n");
        if (Encrypt(json, strlen(json), data, DATA_SIZE))
            handle_error("Cannot encrypt msg\n");
        if (tcpSend(sfd, data, strlen(data), l_addr, sv, MSG) < 0)
            handle_error("Light controller: send command to the server.\n");
    }
    print_message("The server closed the connection.\n");
    return 0;
}

static int runLightController(char *argv[])
{
    (void)argv;
    char sv_addr[16];
    uint16_t sv_port;

    if (recvDataServer(sv_addr, &sv_port) == -1)
        handle_error("Light controller: error recv data from the server.\n");

    int sfd;
    struct sockaddr_in sv, l_addr;
    char data[DATA_SIZE];

    if ((sfd = createRawSocket()) == -1)
        handle_error("Light controller: error create raw socket.\n");

    if (fillSockaddrIn(&sv, sv_addr, sv_port) == -1)
        handle_error("Light controller: error fill sockaddr_in for server.\n");
    srand(time(NULL));
    if (fillSockaddrIn(&l_addr, argv[1], 45000 + rand() % 10000) == -1)
        handle_error(
            "Light controller: error fill sockaddr_in for local addr.\n");

    print_message("Connect to server...\n");
    if (tcpConnect(sfd, &l_addr, &sv) < 0)
        handle_error("Light controller: error connection to the server.\n");

    flag_init = 1;
    memcpy(&server_addr, &sv, sizeof(struct sockaddr_in));
    memcpy(&local_addr, &l_addr, sizeof(struct sockaddr_in));
    sock_fd = sfd;

    buildJson(data, "C", argv[2], NULL);
    if (parse(data) == -1)
        handle_error("Light controller: error parse json for connect.\n");

    char data_encr[DATA_SIZE];
    if (Encrypt(data, strlen(data), data_encr, sizeof(data_encr)))
        handle_error("Light controller: error encrypt msg.\n");
    if (tcpSend(sfd, data_encr, strlen(data_encr), &l_addr, &sv, MSG) < 0)
        handle_error(
            "Light controller: error send connect json to the server.\n");
    print_message("Connect to server success!\n");

    if (handlerLightController(sfd, data, &l_addr, &sv) == -1) return -1;
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc != 3)
        handle_error(
            "Incorrect arguments.\nUsage: ./<file_exe> <ip> <dev_name>\n");
    print_message("Light controller: run.\n");

    signal(SIGINT, sigintHandler);

    if (runLightController(argv) == -1) exit(EXIT_FAILURE);
    exit(EXIT_SUCCESS);
}