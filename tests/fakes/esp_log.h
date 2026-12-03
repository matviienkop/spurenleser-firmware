#pragma once
#ifdef TRACKER_LOG_TEST
void test_log(const char *tag,const char *format,...);
#define ESP_LOGW(...) test_log(__VA_ARGS__)
#define ESP_LOGI(...) test_log(__VA_ARGS__)
#else
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
#endif
