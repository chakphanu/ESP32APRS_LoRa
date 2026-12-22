#pragma once
using gpio_num_t = int;
constexpr int GPIO_INTR_POSEDGE = 1, GPIO_INTR_LOW_LEVEL = 4, GPIO_INTR_HIGH_LEVEL = 5;
constexpr gpio_num_t GPIO_NUM_0 = 0;
void gpio_wakeup_enable(gpio_num_t, int);
void gpio_wakeup_disable(gpio_num_t);
void gpio_set_intr_type(gpio_num_t, int);
void gpio_intr_enable(gpio_num_t);
void gpio_intr_disable(gpio_num_t);
