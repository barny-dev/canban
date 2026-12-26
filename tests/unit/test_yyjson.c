#include <stdio.h>
#include <string.h>
#include <yyjson.h>

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__,    \
                    #condition);                                                \
            return 1;                                                           \
        }                                                                       \
    } while (0)

int main(void)
{
    const char *input = "{\"stage\":1,\"name\":\"canban\"}";
    yyjson_doc *doc = yyjson_read(input, strlen(input), 0);
    CHECK(doc != NULL);
    yyjson_val *root = yyjson_doc_get_root(doc);
    CHECK(yyjson_is_obj(root));
    CHECK(yyjson_get_int(yyjson_obj_get(root, "stage")) == 1);
    const char *name = yyjson_get_str(yyjson_obj_get(root, "name"));
    CHECK(name != NULL && strcmp(name, "canban") == 0);
    yyjson_doc_free(doc);
    return 0;
}
