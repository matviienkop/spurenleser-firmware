#include "upload_queue.h"
#include "storage.h"
#include "nvs.h"
#include "cJSON.h"
#include "psa/crypto.h"
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <inttypes.h>

static char scope[128];
static uint64_t acknowledged;
static bool append(upload_batch_t *batch,const char *record,size_t size)
{
    cJSON *event=cJSON_ParseWithLength(record,size);
    if(!event)return false;
    const cJSON *device=cJSON_GetObjectItemCaseSensitive(event,"device"),*boot=cJSON_GetObjectItemCaseSensitive(event,"boot"),*seq=cJSON_GetObjectItemCaseSensitive(event,"seq");
    if(!cJSON_IsString(device)||!cJSON_IsString(boot)||!cJSON_IsNumber(seq)){cJSON_Delete(event);return false;}
    size_t used=strlen(batch->body);
    while(size && (record[size-1]=='\n' || record[size-1]=='\r'))size--;
    if(batch->count>=UPLOAD_BATCH || used+size+4>=sizeof(batch->body)){cJSON_Delete(event);return false;}
    snprintf(batch->ids[batch->count],sizeof(batch->ids[0]),"%s:%s:%.0f",device->valuestring,boot->valuestring,seq->valuedouble);
    if(batch->count)batch->body[used++]=',';
    memcpy(batch->body+used,record,size);batch->body[used+size]=0;batch->count++;
    cJSON_Delete(event);return true;
}
static bool visit(void *ctx,uint64_t position,const char *data,size_t size)
{
    upload_batch_t *batch=ctx;
    if(!append(batch,data,size))return false;
    batch->position=position;return batch->count<UPLOAD_BATCH;
}
bool upload_queue_read(const char *server,upload_batch_t *batch)
{
    if(strcmp(scope,server)) {
        nvs_handle_t handle;if(nvs_open("upload",NVS_READWRITE,&handle)!=ESP_OK)return false;
        char previous[128];size_t len=sizeof(previous);acknowledged=0;
        if(nvs_get_str(handle,"server",previous,&len)==ESP_OK && !strcmp(previous,server))nvs_get_u64(handle,"cursor",&acknowledged);
        else if(nvs_set_str(handle,"server",server)!=ESP_OK || nvs_set_u64(handle,"cursor",0)!=ESP_OK || nvs_commit(handle)!=ESP_OK){nvs_close(handle);return false;}
        nvs_close(handle);snprintf(scope,sizeof(scope),"%s",server);
    }
    memset(batch,0,sizeof(*batch));strcpy(batch->body,"{\"events\":[");
    journal_flash_after(acknowledged,visit,batch);
    if(!batch->count) {
        DIR *dir=opendir("/sd");if(!dir)return false;
        uint8_t hash[32];size_t written=0;char hash_hex[17];
        if(psa_crypto_init()!=PSA_SUCCESS || psa_hash_compute(PSA_ALG_SHA_256,(const uint8_t *)server,strlen(server),hash,sizeof(hash),&written)!=PSA_SUCCESS){closedir(dir);return false;}
        for(unsigned i=0;i<8;i++)snprintf(hash_hex+i*2,3,"%02x",hash[i]);
        struct dirent *entry;
        while((entry=readdir(dir))) {
            size_t len=strlen(entry->d_name);
            if(len!=44 || strncmp(entry->d_name,"track-",6) || strcmp(entry->d_name+38,".jsonl"))continue;
            char path[80];snprintf(path,sizeof(path),"/sd/%.44s",entry->d_name);
            snprintf(batch->ack_path,sizeof(batch->ack_path),"%s.ack-%s",path,hash_hex);
            FILE *ack=fopen(batch->ack_path,"r");long offset=0;if(ack){if(fscanf(ack,"%ld",&offset)!=1 || offset<0)offset=0;fclose(ack);}
            FILE *file=fopen(path,"r");if(!file)continue;
            if(fseek(file,offset,SEEK_SET)){fclose(file);continue;}
            char record[RING_PAYLOAD_SIZE+2];
            while(fgets(record,sizeof(record),file)) {
                if(!strchr(record,'\n') || !append(batch,record,strlen(record)))break;
                batch->offset=ftell(file);
                if(batch->count==UPLOAD_BATCH)break;
            }
            fclose(file);if(batch->count){batch->sd=true;break;}
        }
        closedir(dir);
    }
    if(!batch->count)return false;
    strcat(batch->body,"]}");return true;
}
bool upload_queue_ack(const upload_batch_t *batch)
{
    if(batch->sd) {
        char temporary[190];snprintf(temporary,sizeof(temporary),"%s.tmp",batch->ack_path);
        FILE *file=fopen(temporary,"w");if(!file)return false;
        bool ok=fprintf(file,"%ld\n",batch->offset)>0 && fflush(file)==0 && fsync(fileno(file))==0;
        if(fclose(file))ok=false;
        return ok && rename(temporary,batch->ack_path)==0;
    }
    nvs_handle_t handle;if(nvs_open("upload",NVS_READWRITE,&handle)!=ESP_OK)return false;
    bool ok=nvs_set_u64(handle,"cursor",batch->position)==ESP_OK && nvs_commit(handle)==ESP_OK;nvs_close(handle);
    if(ok)acknowledged=batch->position;
    return ok;
}
