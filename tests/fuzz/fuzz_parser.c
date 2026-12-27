#include "canban/journal.h"
#include "change_codec.h"
#include "manifest.h"
#include <stddef.h>
#include <stdint.h>

int LLVMFuzzerTestOneInput(const uint8_t *data,size_t size)
{
    if (size>65536) return 0;
    cb_manifest manifest; (void)cb_manifest_decode((const char *)data,size,&manifest);
    uint64_t segment,sequence; (void)cb_journal_header_decode(data,size,&segment,&sequence);
    cb_journal_record record; (void)cb_journal_record_decode(data,size,&record);
    (void)cb_changes_visit((const char *)data,size,cb_change_validate_image,NULL);
    return 0;
}
