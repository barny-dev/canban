#include "entity.h"
#include "validation.h"
#include "canban/journal.h"
#include <string.h>

typedef struct field { const char *name; yyjson_val *value; int required; } field;
static int fields(yyjson_val *object,field *f,size_t n)
{
    if (!yyjson_is_obj(object)) return 0;
    for (size_t i=0;i<n;++i) f[i].value=NULL;
    yyjson_obj_iter it=yyjson_obj_iter_with(object); yyjson_val *key;
    while ((key=yyjson_obj_iter_next(&it))) {
        size_t i;
        for (i=0;i<n;++i) if (yyjson_get_len(key)==strlen(f[i].name) &&
            !memcmp(yyjson_get_str(key),f[i].name,yyjson_get_len(key))) break;
        if (i==n || f[i].value) return 0;
        f[i].value=yyjson_obj_iter_get_val(key);
    }
    for (size_t i=0;i<n;++i) if (f[i].required && !f[i].value) return 0;
    return 1;
}
static int ident(yyjson_val *v)
{ return yyjson_is_str(v) && cb_valid_id(yyjson_get_str(v),yyjson_get_len(v)); }
static int str(yyjson_val *v,size_t maximum,int empty,int multiline)
{ return yyjson_is_str(v) && cb_valid_text(yyjson_get_str(v),yyjson_get_len(v),maximum,empty,multiline); }
static int nullable_str(yyjson_val *v,size_t max,int empty,int multiline)
{ return yyjson_is_null(v) || str(v,max,empty,multiline); }
static int positive(yyjson_val *v)
{ return yyjson_is_uint(v) && yyjson_get_uint(v)>0 && yyjson_get_uint(v)<=CB_JOURNAL_MAX_SEQUENCE; }
static int same_string(yyjson_val *a,yyjson_val *b)
{ return yyjson_get_len(a)==yyjson_get_len(b) && !memcmp(yyjson_get_str(a),yyjson_get_str(b),yyjson_get_len(a)); }
static int matches(yyjson_val *v,const char *id)
{ return id && strlen(id)==32 && ident(v) && !memcmp(yyjson_get_str(v),id,32); }
static int unique_fields(yyjson_val *array,const char *first,const char *second)
{
    size_t i,j,ni,nj; yyjson_val *a,*b;
    yyjson_arr_foreach(array,i,ni,a) {
        yyjson_val *ai=yyjson_obj_get(a,first), *an=second?yyjson_obj_get(a,second):NULL;
        yyjson_arr_foreach(array,j,nj,b) {
            if (j>=i) break;
            if (same_string(ai,yyjson_obj_get(b,first)) ||
                (second && same_string(an,yyjson_obj_get(b,second)))) return 0;
        }
    }
    return 1;
}
static int timestamp(yyjson_val *v)
{
    if (!yyjson_is_str(v)) return 0;
    const char *s=yyjson_get_str(v); size_t n=yyjson_get_len(v);
    if (n<20 || !cb_valid_date(s,10) || s[10]!='T' || s[13]!=':' || s[16]!=':') return 0;
    for (size_t i=11;i<19;++i) if (i!=13 && i!=16 && (s[i]<'0' || s[i]>'9')) return 0;
    unsigned h=(unsigned)(s[11]-'0')*10u+(unsigned)(s[12]-'0');
    unsigned m=(unsigned)(s[14]-'0')*10u+(unsigned)(s[15]-'0');
    unsigned sec=(unsigned)(s[17]-'0')*10u+(unsigned)(s[18]-'0');
    if (h>23 || m>59 || sec>60) return 0;
    size_t i=19;
    if (i<n && s[i]=='.') { size_t start=++i; while (i<n && s[i]>='0' && s[i]<='9') ++i; if (i==start) return 0; }
    return (i+1==n && s[i]=='Z') || (i+6==n && !memcmp(s+i,"+00:00",6));
}
static int no_duplicate_keys(yyjson_val *value,unsigned depth)
{
    if (depth>128) return 0;
    if (yyjson_is_str(value) && memchr(yyjson_get_str(value),'\0',yyjson_get_len(value))) return 0;
    if (yyjson_is_obj(value)) {
        yyjson_obj_iter it=yyjson_obj_iter_with(value); yyjson_val *key;
        while ((key=yyjson_obj_iter_next(&it))) {
            if (memchr(yyjson_get_str(key),'\0',yyjson_get_len(key))) return 0;
            yyjson_obj_iter prev=yyjson_obj_iter_with(value); yyjson_val *other;
            while ((other=yyjson_obj_iter_next(&prev)) && other!=key)
                if (same_string(key,other)) return 0;
            if (!no_duplicate_keys(yyjson_obj_iter_get_val(key),depth+1)) return 0;
        }
    } else if (yyjson_is_arr(value)) {
        yyjson_arr_iter it=yyjson_arr_iter_with(value); yyjson_val *item;
        while ((item=yyjson_arr_iter_next(&it))) if (!no_duplicate_keys(item,depth+1)) return 0;
    }
    return 1;
}
int cb_entity_valid_config(yyjson_val *config)
{ return yyjson_is_obj(config) && no_duplicate_keys(config,0); }
int cb_entity_valid_board(yyjson_val *image,const char *id)
{
    field f[]={{"id",NULL,1},{"prefix",NULL,1},{"name",NULL,1},{"description",NULL,1},
               {"revision",NULL,1},{"next_card_number",NULL,1},{"columns",NULL,1},
               {"labels",NULL,1},{"config",NULL,0}};
    if (!fields(image,f,sizeof(f)/sizeof(*f)) || !matches(f[0].value,id) ||
        !yyjson_is_str(f[1].value) || !cb_valid_prefix(yyjson_get_str(f[1].value),yyjson_get_len(f[1].value)) ||
        !str(f[2].value,512,0,0) || !str(f[3].value,256u*1024u,1,1) ||
        !positive(f[4].value) || !positive(f[5].value) || !yyjson_is_arr(f[6].value) ||
        yyjson_arr_size(f[6].value)<1 || yyjson_arr_size(f[6].value)>64 ||
        !yyjson_is_arr(f[7].value) || yyjson_arr_size(f[7].value)>128 ||
        (f[8].value && !yyjson_is_null(f[8].value) &&
         !cb_entity_valid_config(f[8].value))) return 0;
    size_t i,ni; yyjson_val *v;
    yyjson_arr_foreach(f[6].value,i,ni,v) {
        field c[]={{"id",NULL,1},{"name",NULL,1},{"wip_limit",NULL,0}};
        if (!fields(v,c,3) || !ident(c[0].value) || !str(c[1].value,512,0,0) ||
            (c[2].value && !yyjson_is_null(c[2].value) && !positive(c[2].value))) return 0;
    }
    yyjson_arr_foreach(f[7].value,i,ni,v) {
        field l[]={{"id",NULL,1},{"name",NULL,1}};
        if (!fields(v,l,2) || !ident(l[0].value) || !str(l[1].value,512,0,0)) return 0;
    }
    return unique_fields(f[6].value,"id","name") && unique_fields(f[7].value,"id","name");
}
int cb_entity_valid_card(yyjson_val *image,const char *board_id,const char *card_id)
{
    field f[]={{"id",NULL,1},{"board_id",NULL,1},{"number",NULL,1},{"title",NULL,1},
      {"description",NULL,1},{"column_id",NULL,1},{"position",NULL,1},{"labels",NULL,1},
      {"assignee",NULL,1},{"priority",NULL,1},{"due_date",NULL,1},{"created_at",NULL,1},
      {"updated_at",NULL,1},{"revision",NULL,1},{"checklist",NULL,0}};
    if (!fields(image,f,sizeof(f)/sizeof(*f)) || !matches(f[0].value,card_id) ||
        !matches(f[1].value,board_id) || !positive(f[2].value) || !str(f[3].value,512,0,0) ||
        !str(f[4].value,256u*1024u,1,1) || !ident(f[5].value) || !positive(f[6].value) ||
        !yyjson_is_arr(f[7].value) || yyjson_arr_size(f[7].value)>128 ||
        !nullable_str(f[8].value,512,1,0) ||
        !(yyjson_is_null(f[9].value) || yyjson_equals_str(f[9].value,"low") || yyjson_equals_str(f[9].value,"normal") || yyjson_equals_str(f[9].value,"high") || yyjson_equals_str(f[9].value,"urgent")) ||
        !(yyjson_is_null(f[10].value) || (yyjson_is_str(f[10].value) && cb_valid_date(yyjson_get_str(f[10].value),yyjson_get_len(f[10].value)))) ||
        !timestamp(f[11].value) || !timestamp(f[12].value) || !positive(f[13].value) ||
        (f[14].value && (!yyjson_is_arr(f[14].value) || yyjson_arr_size(f[14].value)>128))) return 0;
    size_t i,j,ni,nj; yyjson_val *a,*b;
    yyjson_arr_foreach(f[7].value,i,ni,a) {
        if (!ident(a)) return 0;
        yyjson_arr_foreach(f[7].value,j,nj,b) { if (j>=i) break; if (same_string(a,b)) return 0; }
    }
    if (f[14].value) {
        yyjson_arr_foreach(f[14].value,i,ni,a) {
            field item[]={{"id",NULL,1},{"text",NULL,1},{"completed",NULL,1}};
            if (!fields(a,item,3) || !ident(item[0].value) || !str(item[1].value,512,0,0) || !yyjson_is_bool(item[2].value)) return 0;
        }
        if (!unique_fields(f[14].value,"id",NULL)) return 0;
    }
    return 1;
}
