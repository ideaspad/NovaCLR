#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
static void failed(const char *expr, int line) {
    char message[1024] = {0};
    uint32_t length = 0;
    (void)novaclr_diagnostic(message, sizeof(message), &length);
    fprintf(stderr, "FAIL line=%d expr=%s diagnostic=%s\n", line, expr, message);
    exit(1);
}
#define CHECK(expr) do { ++checks; if (!(expr)) failed(#expr, __LINE__); } while (0)
static uint64_t context;
static uint64_t load_image(const char *path) {
    FILE *f = fopen(path,"rb");
    CHECK(f != NULL && fseek(f,0,SEEK_END)==0);
    long bytes = ftell(f);
    CHECK(bytes>0 && bytes <= 64*1024*1024 && fseek(f,0,SEEK_SET)==0);
    uint8_t *data = malloc((size_t)bytes);
    CHECK(data && fread(data,1,(size_t)bytes,f)==(size_t)bytes);
    CHECK(fclose(f)==0);
    uint64_t image = 0;
    CHECK(novaclr_load(context,data,(uint32_t)bytes,&image)==0 && image);
    free(data);
    return image;
}
static uint64_t resolve(uint64_t image,const char* name){
    uint64_t method = 0;
    CHECK(novaclr_resolve(context,image,"Entry",name,"i32(i32)",&method)==0 && method);
    return method;
}
static int32_t invoke(uint64_t method, int32_t input) {
    int32_t result = INT32_MIN;
    CHECK(novaclr_invoke_i32(context,method,&input,1,&result)==0);
    return result;
}
static void check_diag(const char *expected) {
    uint32_t n = 0, m = 0;
    char msg[1025], before[1025];
    memset(msg,0x4d,sizeof(msg));
    memcpy(before,msg,sizeof(msg));
    CHECK(novaclr_diagnostic(NULL,0,&n)==0);
    CHECK(n==strlen(expected)+1 && n<=1024);
    CHECK(novaclr_diagnostic(msg,n-1,&m)==9 && m==n);
    CHECK(memcmp(msg,before,sizeof(msg))==0);
    CHECK(novaclr_diagnostic(NULL,1,&m)==2);
    CHECK(novaclr_diagnostic(msg,n,NULL)==2);
    CHECK(memcmp(msg,before,sizeof(msg))==0);
    CHECK(novaclr_diagnostic(msg,n,&m)==0 && m==n && memcmp(msg,expected,n)==0 && msg[n]==0x4d);
    memset(msg,0x4d,sizeof(msg));
    CHECK(novaclr_diagnostic(msg,sizeof(msg),&m)==0 && m==n && memcmp(msg,expected,n)==0 && msg[n]==0x4d);
}
static void check_success(uint64_t read, uint64_t recover, int32_t effects,const char *expected) {
    CHECK(invoke(read,0)==effects);
    CHECK(invoke(recover,INT32_MIN)==1);
    CHECK(invoke(recover,-93)==93);
    check_diag(expected);
    printf("effects=%d needed=%zu %s\n", (int)effects, strlen(expected)+1,expected);
}
#define ABS "0x0600000B IL_000D: System.OverflowException [Caller.dll!Entry.EscapeAbs] origin=0x06000639 IL_000A [System.Private.CoreLib.dll!System.Math.ThrowNegateTwosCompOverflow]"
#define CLAMP "0x0600000C IL_000D: System.ArgumentException [Caller.dll!Entry.EscapeClamp] origin=0x06000693 IL_001B [System.Private.CoreLib.dll!System.Math.ThrowMinMaxException]"
int main(int argc,char **argv) {
    CHECK(argc==6 && novaclr_abi_version()==NOVACLR_ABI_V1);
    CHECK(novaclr_create(NOVACLR_ABI_V1,&context)==0 && context);
    for (int i=1; i<5; ++i) (void)load_image(argv[i]);
    uint64_t caller=load_image(argv[5]);
    uint64_t absolute=resolve(caller,"EscapeAbs");
    uint64_t clamp=resolve(caller,"EscapeClamp");
    uint64_t read=resolve(caller,"ReadEffects");
    uint64_t recover=resolve(caller,"AfterFailure");
    CHECK(invoke(read,0)==0);
    int32_t input=INT32_MIN, result=0x12345678;
    CHECK(novaclr_invoke_i32(context,absolute,&input,1,&result)==6 && result==0x12345678);
    check_diag("invoke: " ABS);
    check_success(read,recover,11,"invoke: " ABS);
    input=1;
    CHECK(novaclr_invoke_i32(context,clamp,&input,1,&result)==6 && result==0x12345678);
    check_diag("invoke: " CLAMP);
    check_success(read,recover,22,"invoke: " CLAMP);
    int32_t abs_batch[4]={-2,INT32_MIN,INT32_MIN,9};
    int32_t copy[4];
    memcpy(copy,abs_batch,sizeof(copy));
    CHECK(novaclr_invoke_i32_batch(context,absolute,abs_batch,1,4,abs_batch)==6);
    CHECK(memcmp(copy,abs_batch,sizeof(copy))==0);
    check_diag("invoke: row=1 " ABS);
    check_success(read,recover,44,"invoke: row=1 " ABS);
    int32_t clamp_batch[4]={-1,0,1,INT32_MAX};
    int32_t output[4]={1,2,3,4};
    memcpy(copy,output,sizeof(copy));
    CHECK(novaclr_invoke_i32_batch(context,clamp,clamp_batch,1,4,output)==6);
    CHECK(memcmp(copy,output,sizeof(output))==0);
    check_diag("invoke: row=2 " CLAMP);
    check_success(read,recover,77,"invoke: row=2 " CLAMP);
    int32_t first[3]={INT32_MIN,-3,-5};
    CHECK(novaclr_invoke_i32_batch(context,absolute,first,1,3,output)==6);
    CHECK(memcmp(copy,output,sizeof(output))==0);
    check_diag("invoke: row=0 " ABS);
    check_success(read,recover,88,"invoke: row=0 " ABS);
    int32_t valid[3]={-3,4,-5};
    CHECK(novaclr_invoke_i32_batch(context,absolute,valid,1,3,output)==0);
    CHECK(output[0]==92 && output[1]==104 && output[2]==116 && output[3]==4);
    check_success(read,recover,121,"invoke: row=0 " ABS);
    CHECK(novaclr_destroy(context)==0);
    printf("PASS checks=%u\n",checks);
    return 0;
}

