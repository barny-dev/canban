#include "manifest.h"
#include "validation.h"
#include "canban/journal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

cb_manifest_status cb_manifest_decode(const char *json, size_t length, cb_manifest *out)
{
    if (out) memset(out,0,sizeof(*out));
    if (!json || !out) return CB_MANIFEST_INVALID;
    yyjson_read_err error;
    yyjson_doc *doc=yyjson_read_opts((char *)(void *)json,length,0,NULL,&error);
    if (!doc) return error.code==YYJSON_READ_ERROR_MEMORY_ALLOCATION?CB_MANIFEST_OUT_OF_MEMORY:CB_MANIFEST_INVALID;
    yyjson_val *root=yyjson_doc_get_root(doc);
    if (!yyjson_is_obj(root)) { yyjson_doc_free(doc); return CB_MANIFEST_INVALID; }
    unsigned seen=0; int unknown=0; uint64_t version=0, seq=0; char id[33]={0};
    yyjson_obj_iter iter=yyjson_obj_iter_with(root); yyjson_val *key;
    cb_manifest_status result=CB_MANIFEST_INVALID; int version_seen=0;
    while ((key=yyjson_obj_iter_next(&iter)) != NULL) {
        if (yyjson_get_len(key)==14 && !memcmp(yyjson_get_str(key),"format_version",14)) {
            yyjson_val *value=yyjson_obj_iter_get_val(key);
            if (version_seen || !yyjson_is_uint(value)) goto done;
            version_seen=1; version=yyjson_get_uint(value);
        }
    }
    if (!version_seen) goto done;
    if (version!=1) { result=CB_MANIFEST_UNSUPPORTED; goto done; }
    iter=yyjson_obj_iter_with(root);
    while ((key=yyjson_obj_iter_next(&iter)) != NULL) {
        yyjson_val *value=yyjson_obj_iter_get_val(key); const char *name=yyjson_get_str(key);
        size_t key_len=yyjson_get_len(key); unsigned bit=0;
        if (key_len==14 && !memcmp(name,"format_version",14)) {
            bit=1; if (!yyjson_is_uint(value)) goto done; version=yyjson_get_uint(value);
        } else if (key_len==11 && !memcmp(name,"database_id",11)) {
            bit=2; if (!yyjson_is_str(value) || !cb_valid_id(yyjson_get_str(value),yyjson_get_len(value))) goto done;
            memcpy(id,yyjson_get_str(value),32);
        } else if (key_len==19 && !memcmp(name,"checkpoint_sequence",19)) {
            bit=4; if (!yyjson_is_uint(value)) goto done; seq=yyjson_get_uint(value);
            if (seq>CB_JOURNAL_MAX_SEQUENCE) goto done;
        } else { unknown=1; continue; }
        if (seen & bit) goto done;
        seen |= bit;
    }
    if (!(seen&1)) goto done;
    if (version!=1) { result=CB_MANIFEST_UNSUPPORTED; goto done; }
    if (seen!=7 || unknown) goto done;
    memcpy(out->database_id,id,sizeof(id)); out->checkpoint_sequence=seq;
    result=CB_MANIFEST_OK;
done:
    yyjson_doc_free(doc); return result;
}
cb_manifest_status cb_manifest_encode(const cb_manifest *m, char **out, size_t *length)
{
    if (out) *out=NULL;
    if (length) *length=0;
    if (!m || !out || !length || m->database_id[32]!='\0' ||
        !cb_valid_id(m->database_id,32) || m->checkpoint_sequence>CB_JOURNAL_MAX_SEQUENCE)
        return CB_MANIFEST_INVALID;
    const char *format="{\n  \"format_version\": 1,\n  \"database_id\": \"%s\",\n  \"checkpoint_sequence\": %llu\n}\n";
    int n=snprintf(NULL,0,format,m->database_id,(unsigned long long)m->checkpoint_sequence);
    if (n<0) return CB_MANIFEST_INVALID;
    char *result=malloc((size_t)n+1);
    if (!result) return CB_MANIFEST_OUT_OF_MEMORY;
    if (snprintf(result,(size_t)n+1,format,m->database_id,(unsigned long long)m->checkpoint_sequence)!=n) {
        free(result); return CB_MANIFEST_INVALID;
    }
    *out=result; *length=(size_t)n; return CB_MANIFEST_OK;
}
