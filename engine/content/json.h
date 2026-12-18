/* json.h - a small JSON reader for content packs. Values live in one block freed at once; numbers are doubles, texts are
 * UTF-8. Comments (// and block) and a comma after the last item are accepted. Holds no game data. */
#ifndef YYH_JSON_H
#define YYH_JSON_H
#include <stddef.h>
typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct JVal {
  JType type;
  int line;                     /* where it starts in the file, for messages */
  double num;                   /* J_NUM; J_BOOL: 0 or 1 */
  const char *str;              /* J_STR */
  const char *key;              /* its name in an object; "" in a list: one may stand where an object should */
  struct JVal *child, *next;    /* J_ARR / J_OBJ: the items in order */
  int count;
} JVal;
typedef struct JDoc { JVal *root; void *blocks; } JDoc;

int j_parse(JDoc *d, const char *text, size_t n, char *err, size_t errn);   /* 0 ok, -1 with "line N: ..." in err */
void j_free(JDoc *d);
const JVal *j_get(const JVal *o, const char *key);                          /* NULL: not there (or o is no object) */
const JVal *j_at(const JVal *a, int i);
double j_num(const JVal *o, const char *key, double def);
int j_int(const JVal *o, const char *key, int def);
#define REAL_MOST 1e29f                                  /* of a number that is kept: far from where sums of them stop being numbers */
float real_of(double v);
int int_of(double v);                                     /* the nearest int there is: a pack may say any number */
const char *j_str(const JVal *o, const char *key, const char *def);
#endif
