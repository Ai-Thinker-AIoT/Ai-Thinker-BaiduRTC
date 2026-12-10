CC      = gcc
CFLAGS  = -std=c99 -Wall -Wextra -Werror \
          -I../api -I../internal -I../pal/api -I../../app/provisioning \
          -I../../chips/bl616cl/config \
          -DAXK_RTOS_TYPE=AXK_RTOS_NONE \
          -DAXK_USE_METHOD_2=1 \
          -DAXK_UNIFIED_CMD_ENABLE=1
LDFLAGS =

SRCS    = $(wildcard test_*.c)
OBJS    = $(SRCS:.c=.o)
FSM_OBJ = axk_wifi_fsm.o
TARGET  = test_runner

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(OBJS) $(FSM_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^

$(FSM_OBJ): ../../app/provisioning/axk_wifi_fsm.c ../../app/provisioning/axk_wifi_fsm.h
	$(CC) $(CFLAGS) -c -o $@ $<

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

run: $(TARGET)
	./$(TARGET)
	@echo "All tests passed."

clean:
	rm -f $(OBJS) $(FSM_OBJ) $(TARGET)
