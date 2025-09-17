CC = gcc
SRC = ./src
OBJ = ./obj
LIB = ./lib
INC = ./inc

SRCS_JPARCE = $(wildcard $(SRC)/jparce*.c)   
OBJ_JPARCE = $(patsubst $(SRC)/%.c,$(OBJ)/%.o,$(SRCS_JPARCE)) 

JPARCE_LIB = $(LIB)/libjparce.a

all: $(JPARCE_LIB)

$(JPARCE_LIB): $(OBJ_JPARCE)
	ar rcs $@ $^

$(OBJ)/%.o: $(SRC)/%.c
	gcc -c $< -o $@ -I $(INC)

clean:
	rm $(OBJ_JPARCE) $(JPARCE_LIB)