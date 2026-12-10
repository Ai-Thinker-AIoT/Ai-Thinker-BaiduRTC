#include <stdio.h>
#include <string.h>
#include <FreeRTOS.h>
#include <task.h>
#include <bl_uart.h>

#define CI_CASE_TABLE_STEP1 {"[helloworld]", "start"}
#define CI_CASE_TABLE_STEP2 {"[helloworld]", "helloworld"}
#define CI_CASE_TABLE_STEP3 {"[helloworld]", "end"}

static const char *ci_table_step_init[] = CI_CASE_TABLE_STEP1;
static const char *ci_table_step_log[] = CI_CASE_TABLE_STEP2;
static const char *ci_table_step_end[] = CI_CASE_TABLE_STEP3;
uint8_t printf_enble = 1;
void log_step(const char *step[2])
{
    printf("%s   %s\r\n", step[0], step[1]);
}

void helloworld(void)
{
    log_step(ci_table_step_init);
    log_step(ci_table_step_log);
    log_step(ci_table_step_end);
}
void free_heap_size_task(void *pvParameters)
{
    while (1)
    {
        printf("[%s()-%d]xPortGetFreeHeapSize:%d\r\nxPortGetMinimumEverFreeHeapSize:%d\r\n", __func__, __LINE__, xPortGetFreeHeapSize(), xPortGetMinimumEverFreeHeapSize());
        vTaskDelay(3000);
    }
}

void main(void)
{
    helloworld();
    xTaskCreate(free_heap_size_task, (char *)"free_heap_size_task", 256, NULL, 3, NULL);
}

