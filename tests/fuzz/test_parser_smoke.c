#include <stddef.h>
#include <stdint.h>
#include <string.h>
int LLVMFuzzerTestOneInput(const uint8_t *,size_t);
int main(void)
{
    const char *corpus[]={"", "{}", "{\"changes\":[]}", "{\"format_version\":1}",
        "{\"changes\":[{\"type\":\"board\",\"type\":\"card\"}]}", "CBJNL001", "CBTX",
        "{\"format_version\":1,\"database_id\":\"0123456789abcdef0123456789abcdef\",\"checkpoint_sequence\":0}",
        "{\"changes\":[{\"type\":\"board\",\"action\":\"put\",\"board_id\":\"0123456789abcdef0123456789abcdef\",\"image\":{\"id\":\"0123456789abcdef0123456789abcdef\",\"prefix\":\"CB\",\"name\":\"Board\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[{\"id\":\"0123456789abcdef0123456789abcdee\",\"name\":\"Backlog\"}],\"labels\":[]}}]}"};
    for (size_t i=0;i<sizeof(corpus)/sizeof(*corpus);++i)
        LLVMFuzzerTestOneInput((const uint8_t *)corpus[i],strlen(corpus[i]));
    uint8_t mutated[1024];
    for (size_t seed=0;seed<sizeof(corpus)/sizeof(*corpus);++seed) {
        size_t length=strlen(corpus[seed]);
        if (length>sizeof(mutated)) return 1;
        for (size_t i=0;i<length;++i) {
            memcpy(mutated,corpus[seed],length); mutated[i]^=0x80u;
            LLVMFuzzerTestOneInput(mutated,length);
            LLVMFuzzerTestOneInput((const uint8_t *)corpus[seed],i);
        }
    }
    uint32_t state=0x5eed1234u; uint8_t bytes[256];
    for (size_t n=0;n<10000;++n) {
        state=state*1664525u+1013904223u; size_t length=state%sizeof(bytes);
        for (size_t i=0;i<length;++i) { state=state*1664525u+1013904223u; bytes[i]=(uint8_t)(state>>24); }
        LLVMFuzzerTestOneInput(bytes,length);
    }
    return 0;
}

