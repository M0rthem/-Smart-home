CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -lrt -D_POSIX_C_SOURCE=199309L
SRC_DIR = src
OBJ_DIR = obj
BIN_DIR = bin
LOG_DIR = logs
INCLUDE_DIR = include

# Исходные файлы
SOURCES = $(wildcard $(SRC_DIR)/*.c)
OBJECTS = $(patsubst $(SRC_DIR)/%.c, $(OBJ_DIR)/%.o, $(SOURCES))

all: dirs $(BIN_DIR)/temperature_sensor $(BIN_DIR)/test_server

dirs:
	@mkdir -p $(OBJ_DIR) $(BIN_DIR) $(LOG_DIR)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -I$(INCLUDE_DIR) -c $< -o $@

$(BIN_DIR)/temperature_sensor: $(OBJ_DIR)/temperature_sensor.o $(OBJ_DIR)/network_utils.o
	$(CC) $(CFLAGS) $^ -o $@

$(BIN_DIR)/test_server: $(OBJ_DIR)/test_server.o $(OBJ_DIR)/network_utils.o $(OBJ_DIR)/jparce.o
	$(CC) $(CFLAGS) $^ -o $@

clean:
	rm -rf $(OBJ_DIR)/* $(BIN_DIR)/* $(LOG_DIR)/*

run_sensor: $(BIN_DIR)/temperature_sensor
	sudo $(BIN_DIR)/temperature_sensor

run_server: $(BIN_DIR)/test_server
	sudo $(BIN_DIR)/test_server