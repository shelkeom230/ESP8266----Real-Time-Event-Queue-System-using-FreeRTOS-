/* NodeMCU (ESP8266) FreeRTOS queue demo
 *
 * LEDs  : D0,D1,D2 = number of tasks in queue (binary), D3 = queue full
 * Buttons (active LOW, internal pull-up, other side to GND):
 *   D4 -> 2 s task, D5 -> 3 s task, D6 -> 5 s task, D7 -> HIGH PRIORITY (empties queue)
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"

#define QUEUE_SIZE          7
#define POLL_PERIOD_MS      10
#define DEBOUNCE_TICKS      2   /* 2 * 10 ms = 20 ms stable state required */
#define WORKER_SLICE_MS     50

/* NodeMCU pin label -> ESP8266 GPIO number */
#define PIN_D0  16
#define PIN_D1  5
#define PIN_D2  4
#define PIN_D3  0
#define PIN_D4  2
#define PIN_D5  14
#define PIN_D6  12
#define PIN_D7  13

typedef struct {
    uint32_t duration_ms;
    uint32_t gen;           /* flush_generation at enqueue time */
} task_item_t;

typedef struct {
    int         gpio;
    uint32_t    duration_ms;    /* 0 = high priority / flush */
    const char *name;
} button_t;

static const button_t buttons[] = {
    { PIN_D4, 2000, "2 sec task" },
    { PIN_D5, 3000, "3 sec task" },
    { PIN_D6, 5000, "5 sec task" },
    { PIN_D7,    0, "HIGH PRIORITY" },
};
#define NUM_BUTTONS (sizeof(buttons) / sizeof(buttons[0]))

static QueueHandle_t task_queue = NULL;
static volatile uint32_t flush_generation = 0;

/* ---------- GPIO setup ---------- */
static void gpio_init_all(void)
{
    gpio_config_t out = {
        .pin_bit_mask = (1ULL << PIN_D0) | (1ULL << PIN_D1) |
                        (1ULL << PIN_D2) | (1ULL << PIN_D3),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&out);

    /* Start with all LEDs off */
    gpio_set_level(PIN_D0, 0);
    gpio_set_level(PIN_D1, 0);
    gpio_set_level(PIN_D2, 0);
    gpio_set_level(PIN_D3, 0);

    gpio_config_t in = {
        .pin_bit_mask = (1ULL << PIN_D4) | (1ULL << PIN_D5) |
                        (1ULL << PIN_D6) | (1ULL << PIN_D7),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&in);
}

/* ---------- LED task: shows queue level ---------- */
static void led_task(void *arg)
{
    for (;;) {
        uint32_t n = (uint32_t)uxQueueMessagesWaiting(task_queue);

        gpio_set_level(PIN_D0, (n >> 0) & 1);
        gpio_set_level(PIN_D1, (n >> 1) & 1);
        gpio_set_level(PIN_D2, (n >> 2) & 1);
        gpio_set_level(PIN_D3, (n >= QUEUE_SIZE) ? 1 : 0);

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/* ---------- Button task: non-blocking per-button debounce ---------- */
static void button_task(void *arg)
{
    int stable_state[NUM_BUTTONS];
    int last_raw[NUM_BUTTONS];
    int stable_count[NUM_BUTTONS];

    for (size_t i = 0; i < NUM_BUTTONS; i++) {
        stable_state[i] = 1;    /* idle HIGH due to internal pull-up */
        last_raw[i]     = 1;
        stable_count[i] = 0;
    }

    for (;;) {
        for (size_t i = 0; i < NUM_BUTTONS; i++) {
            int raw = gpio_get_level(buttons[i].gpio);

            if (raw == last_raw[i]) {
                if (stable_count[i] < DEBOUNCE_TICKS) {
                    stable_count[i]++;
                }
            } else {
                last_raw[i]     = raw;
                stable_count[i] = 0;
            }

            /* Trigger once on debounced falling edge (1 -> 0) */
            if (stable_count[i] >= DEBOUNCE_TICKS && raw != stable_state[i]) {
                stable_state[i] = raw;

                if (stable_state[i] == 0) {
                    if (buttons[i].duration_ms == 0) {
                        /* High priority: atomically bump generation & empty queue */
                        taskENTER_CRITICAL();
                        flush_generation++;
                        xQueueReset(task_queue);
                        taskEXIT_CRITICAL();

                        printf("[%s] queue emptied\n", buttons[i].name);
                    } else {
                        BaseType_t sent;
                        uint32_t count = 0;

                        /* Tag item with current generation atomically */
                        taskENTER_CRITICAL();
                        task_item_t item = {
                            .duration_ms = buttons[i].duration_ms,
                            .gen         = flush_generation,
                        };
                        sent = xQueueSend(task_queue, &item, 0);
                        if (sent == pdTRUE) {
                            count = (uint32_t)uxQueueMessagesWaiting(task_queue);
                        }
                        taskEXIT_CRITICAL();

                        if (sent == pdTRUE) {
                            printf("[%s] added, %u in queue\n",
                                   buttons[i].name, (unsigned)count);
                        } else {
                            printf("[%s] queue FULL, task rejected\n", buttons[i].name);
                        }
                    }
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_PERIOD_MS));
    }
}

/* ---------- Worker task: processes queue one by one ---------- */
static void worker_task(void *arg)
{
    task_item_t item;

    for (;;) {
        /* Peek so the running task stays counted on the LEDs */
        if (xQueuePeek(task_queue, &item, portMAX_DELAY) == pdTRUE) {
            /* If flushed right after peek unblocked, abort immediately */
            if (item.gen != flush_generation) {
                printf("Task aborted before start by high priority\n");
                continue;
            }

            printf("Running task of %u ms\n", (unsigned)item.duration_ms);

            uint32_t elapsed = 0;
            while (elapsed < item.duration_ms && item.gen == flush_generation) {
                uint32_t remaining = item.duration_ms - elapsed;
                uint32_t step = (remaining < WORKER_SLICE_MS) ? remaining : WORKER_SLICE_MS;
                vTaskDelay(pdMS_TO_TICKS(step));
                elapsed += step;
            }

            /* Atomically verify generation before popping from queue */
            bool finished = false;
            uint32_t left = 0;

            taskENTER_CRITICAL();
            if (item.gen == flush_generation) {
                xQueueReceive(task_queue, &item, 0);
                left = (uint32_t)uxQueueMessagesWaiting(task_queue);
                finished = true;
            }
            taskEXIT_CRITICAL();

            if (finished) {
                printf("Task finished, %u left\n", (unsigned)left);
            } else {
                printf("Task aborted by high priority\n");
            }
        }
    }
}

void app_main(void)
{
    printf("NodeMCU queue system starting\n");

    gpio_init_all();

    task_queue = xQueueCreate(QUEUE_SIZE, sizeof(task_item_t));
    if (task_queue == NULL) {
        printf("ERROR: failed to create task_queue\n");
        return;
    }

    xTaskCreate(led_task,    "led_task",    2048, NULL, 3, NULL);
    xTaskCreate(button_task, "button_task", 2048, NULL, 5, NULL);
    xTaskCreate(worker_task, "worker_task", 2048, NULL, 4, NULL);
}