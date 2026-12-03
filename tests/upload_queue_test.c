#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../main/upload_queue.c"
static flash_ring_t ring;
static unsigned char memory[8*RING_SECTOR_SIZE];
static char persisted_server[128],pending_server[128];
static uint64_t persisted_cursor,pending_cursor;
static bool fail_commit;
static bool read_bytes(void *ctx,size_t offset,void *data,size_t size){(void)ctx;memcpy(data,memory+offset,size);return true;}
static bool write_bytes(void *ctx,size_t offset,const void *data,size_t size){(void)ctx;memcpy(memory+offset,data,size);return true;}
static bool erase_bytes(void *ctx,size_t offset,size_t size){(void)ctx;memset(memory+offset,255,size);return true;}
bool journal_flash_after(uint64_t after,ring_position_fn fn,void *context){return flash_ring_visit_after(&ring,after,fn,context);}
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *handle){(void)name;(void)mode;*handle=1;strcpy(pending_server,persisted_server);pending_cursor=persisted_cursor;return ESP_OK;}
esp_err_t nvs_get_str(nvs_handle_t h,const char *name,char *out,size_t *size){(void)h;(void)name;if(!persisted_server[0])return -1;assert(*size>strlen(persisted_server));strcpy(out,persisted_server);return ESP_OK;}
esp_err_t nvs_set_str(nvs_handle_t h,const char *name,const char *value){(void)h;(void)name;strcpy(pending_server,value);return ESP_OK;}
esp_err_t nvs_get_u64(nvs_handle_t h,const char *name,uint64_t *out){(void)h;(void)name;*out=persisted_cursor;return ESP_OK;}
esp_err_t nvs_set_u64(nvs_handle_t h,const char *name,uint64_t value){(void)h;(void)name;pending_cursor=value;return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t h){(void)h;if(fail_commit)return -1;strcpy(persisted_server,pending_server);persisted_cursor=pending_cursor;return ESP_OK;}
void nvs_close(nvs_handle_t h){(void)h;}
int main(void){
 memset(memory,255,sizeof(memory));ring_io_t io={NULL,sizeof(memory),read_bytes,write_bytes,erase_bytes};assert(flash_ring_open(&ring,io));
 for(unsigned i=1;i<=40;i++){char record[256];int n=snprintf(record,sizeof(record),"{\"device\":\"000000000001\",\"boot\":\"00000000000000000000000000000001\",\"seq\":%u}\n",i);assert(flash_ring_append(&ring,record,n));}
 upload_batch_t first,next;
 assert(upload_queue_read("https://one.test",&first) && first.count==16);
 assert(upload_queue_read("https://one.test",&next) && !strcmp(first.body,next.body));
 fail_commit=true;assert(!upload_queue_ack(&first));assert(upload_queue_read("https://one.test",&next) && !strcmp(first.body,next.body));
 fail_commit=false;assert(upload_queue_ack(&first));
 assert(upload_queue_read("https://one.test",&next) && next.count==16 && strstr(next.ids[0],":17"));
 scope[0]=0;acknowledged=0;assert(flash_ring_open(&ring,io));
 assert(upload_queue_read("https://one.test",&next) && strstr(next.ids[0],":17"));assert(upload_queue_ack(&next));
 assert(upload_queue_read("https://one.test",&next) && next.count==8 && strstr(next.ids[0],":33"));assert(upload_queue_ack(&next));
 assert(!upload_queue_read("https://one.test",&next));
 assert(upload_queue_read("https://two.test",&next) && !strcmp(first.body,next.body));
 puts("PASS: upload batches, lost acknowledgement, failed cursor commit, reboot resume, server scope");
}
