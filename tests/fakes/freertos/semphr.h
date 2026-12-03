#pragma once
typedef int SemaphoreHandle_t;
static inline SemaphoreHandle_t xSemaphoreCreateMutex(void) {return 1;}
static inline void xSemaphoreTake(SemaphoreHandle_t a,int b) {(void)a;(void)b;}
static inline void xSemaphoreGive(SemaphoreHandle_t a) {(void)a;}
