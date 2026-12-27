#include <stddef.h>
#include <stdint.h>
#include <string.h>
int LLVMFuzzerTestOneInput(const uint8_t *,size_t);
int main(void)
{
    const char *corpus[]={"", "{}", "{\"changes\":[]}", "{\"format_version\":1}",
        "{\"changes\":[{\"type\":\"board\",\"type\":\"card\"}]}", "CBJNL001", "CBTX"};
    for (size_t i=0;i<sizeof(corpus)/sizeof(*corpus);++i)
        LLVMFuzzerTestOneInput((const uint8_t *)corpus[i],strlen(corpus[i]));
    uint32_t state=0x5eed1234u; uint8_t bytes[256];
    for (size_t n=0;n<10000;++n) {
        state=state*1664525u+1013904223u; size_t length=state%sizeof(bytes);
        for (size_t i=0;i<length;++i) { state=state*1664525u+1013904223u; bytes[i]=(uint8_t)(state>>24); }
        LLVMFuzzerTestOneInput(bytes,length);
    }
    return 0;
}
