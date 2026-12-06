#pragma once
#define GPIO_NUM_25 25
#define GPIO_NUM_4 4
#define GPIO_MODE_OUTPUT 1
static inline int gpio_set_direction(int pin,int mode) {(void)pin;(void)mode;return 0;}
#ifdef TRACKER_LOG_TEST
int gpio_set_level(int pin,int level);
#else
static inline int gpio_set_level(int pin,int level) {(void)pin;(void)level;return 0;}
#endif
