#include <arpa/inet.h>
#include <broadcast.h>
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

#define DATA_SIZE 436
#define TOKEN_JSON_SIZE 32
#define BUF_SIZE 16
#define MY_IP "192.168.10.113"

#define handle_error(msg)                       \
    do                                          \
    {                                           \
        write(STDERR_FILENO, msg, strlen(msg)); \
        return -1;                              \
    } while (0)

#define print_message(msg) write(STDOUT_FILENO, msg, strlen(msg))
#define print_message(msg) write(STDOUT_FILENO, msg, strlen(msg))

typedef enum
{
    LIGHT_ON,
    LIGHT_OFF,
    LIGHT_ACCIDENT,
} state_light_t;

static void sigintHandler(int sig __attribute__((unused)))
{
    print_message("Light controller: exit.\n");
    exit(EXIT_SUCCESS);
}

static int getrand(int min, int max)
{
    return (double)rand() / (RAND_MAX + 1.0) * (max - min + min);
}

static int buildJson(char *dest, const char *cmd, const char *dev,
                     const char *state)
{
    if (dest == NULL || cmd == NULL || (dev != NULL && state != NULL))
        return -1;
    snprintf(dest, DATA_SIZE, "{\"type\": \"LS\", \"cmd\": \"%s\"", cmd);
    if (dev != NULL)
        snprintf(dest + strlen(dest) + 1, DATA_SIZE - strlen(dest) - 1,
                 ", \"dev\": \"%s\"", dev);
    if (state != NULL)
        snprintf(dest + strlen(dest) + 1, DATA_SIZE - strlen(dest) - 1,
                 ", \"status\": \"ok\", \"new_state\": \"%s\"", state);
    snprintf(dest + strlen(dest) + 1, DATA_SIZE - strlen(dest) - 1, "}");
    return 0;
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

    while (1)
    {
        if (tcpRecv(sfd, data, DATA_SIZE, l_addr, sv) == -1)
            handle_error(
                "Light controller: error recv data from the server.\n");
        jGetVal(data, "cmd", value);
        if (strcmp(value, "accident") == 0)
        {
            setStateLight(0, LIGHT_ACCIDENT, &state_light);
            sprintf(number, "%d", state_light);
            buildJson(data, "send", NULL, number);
        }
        else if (strcmp(value, "CC") == 0)
        {
            break;
        }
        else if (strcmp(value, "set_light") == 0)
        {
            long id;
            state_light_t state;

            jGetVal(data, "id", value);
            id = strtol(value, NULL, 10);
            jGetVal(data, "state", value);
            if (strcmp(value, "on") == 0)
                state = LIGHT_ON;
            else
                state = LIGHT_OFF;
            setStateLight(id, state, &state_light);
            sprintf(number, "%d", state_light);
            snprintf(data, DATA_SIZE,
                     "{\"type\": \"LC\", \"cmd\": \"send\", \"status\": "
                     "\"ok\", \"new_state\": %d}",
                     state_light);
        }
        else
        {
            buildJson(data, "\"CC\"", NULL, NULL);
            tcpSend(sfd, data, strlen(data), l_addr, sv, EXIT);
            handle_error("Light controller: recv unknown command.\n");
            handle_error("Light controller: recv unknown command.\n");
        }
        if (parse(data) == -1)
            handle_error("Light controller: error parse json for send data.\n");
        if (tcpSend(sfd, data, strlen(data), l_addr, sv, MSG) == -1)
            handle_error("Light controller: send command to the server.\n");
    }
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
    if ((sfd = createRawSocket()) == -1)
        handle_error("Light controller: error create raw socket.\n");

    if (fillSockaddrIn(&sv, sv_addr, sv_port) == -1)
        handle_error("Light controller: error fill sockaddr_in for server.\n");
    if (fillSockaddrIn(&l_addr, MY_IP, getrand(42500, 57500)) == -1)
        handle_error(
            "Light controller: error fill sockaddr_in for local addr.\n");

    if (tcpConnect(sfd, &l_addr, &sv) == -1)
        handle_error("Light controller: error connection to the server.\n");

    char data[DATA_SIZE];
    snprintf(data, DATA_SIZE,
             "{\"type\": \"LC\", \"cmd\": \"C\", \"dev\": \"%s\"}", argv[1]);
    if (parse(data) == -1)
        handle_error("Light controller: error parse json for connect.\n");

    if (tcpSend(sfd, data, strlen(data), &l_addr, &sv, MSG) == -1)
        handle_error(
            "Light controller: error send connect json to the server.\n");

    if (handlerLightController(sfd, data, &l_addr, &sv) == -1) return -1;
    return 0;
}

int main(int argc, char *argv[])
{
    srand(time(NULL));
    if (argc != 2) handle_error("Incorrect arguments.\n");
    print_message("Light controller: run.\n");

    signal(SIGINT, sigintHandler);

    if (runLightController(argv) == -1) exit(EXIT_FAILURE);
    exit(EXIT_SUCCESS);
}