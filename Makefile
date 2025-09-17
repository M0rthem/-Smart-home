CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -lrt -D_POSIX_C_SOURCE=199309L

# Директории
SRC_DIR = src
OBJ_DIR = obj
BIN_DIR = bin
LIB_DIR = lib
LOG_DIR = logs
INC_DIR = include

# Исходные файлы (только существующие)
SOURCES = $(wildcard $(SRC_DIR)/*.c)
OBJECTS = $(patsubst $(SRC_DIR)/%.c, $(OBJ_DIR)/%.o, $(SOURCES))

# Специфичные файлы для библиотеки jparce
SRCS_JPARCE = $(SRC_DIR)/jparce.c
OBJ_JPARCE = $(OBJ_DIR)/jparce.o
JPARCE_LIB = $(LIB_DIR)/libjparce.a

# Цели по умолчанию - только то, что есть
all: dirs $(JPARCE_LIB) $(BIN_DIR)/temperature_sensor $(BIN_DIR)/test_server

# Создание необходимых директорий
dirs:
	@mkdir -p $(OBJ_DIR) $(BIN_DIR) $(LIB_DIR) $(LOG_DIR)

# Сборка библиотеки jparce
$(JPARCE_LIB): $(OBJ_JPARCE)
	ar rcs $@ $^

# Компиляция объектных файлов
$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -I$(INC_DIR) -c $< -o $@

# Сборка исполняемых файлов (только существующие)
$(BIN_DIR)/temperature_sensor: $(OBJ_DIR)/temperature_sensor.o $(OBJ_DIR)/network_utils.o
	$(CC) $(CFLAGS) $^ -o $@

$(BIN_DIR)/test_server: $(OBJ_DIR)/test_server.o $(OBJ_DIR)/network_utils.o $(OBJ_JPARCE)
	$(CC) $(CFLAGS) $^ -L$(LIB_DIR) -ljparce -o $@

# Очистка
clean:
	rm -rf $(OBJ_DIR)/* $(BIN_DIR)/* $(LIB_DIR)/* $(LOG_DIR)/*

# Запуск компонентов (только существующие)
run_sensor: $(BIN_DIR)/temperature_sensor
	$(BIN_DIR)/temperature_sensor

run_server: $(BIN_DIR)/test_server
	$(BIN_DIR)/test_server

# Вспомогательные цели
.PHONY: all dirs clean run_sensor run_server
