#pragma once
#define GPIO_IS_VALID_GPIO(pin) ((pin) >= 0 && (pin) < 49 && (pin) != 24)
#define GPIO_IS_VALID_OUTPUT_GPIO(pin) (GPIO_IS_VALID_GPIO(pin) && (pin) != 34)
enum gpio_num_t {};
#define ESP_OK 0
int gpio_set_level(gpio_num_t pin, unsigned level);
