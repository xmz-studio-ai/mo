/*
 * mo_rt.h -- 墨 (Mo) 编译目标的 C 运行时
 *
 * 编译 Mo -> C 时生成的代码 #include 这个头文件。
 * 用 C99 写：clang -std=c99 -O1 x.c -o x
 *
 * 值表示：统一为 MoVal*（堆对象），tag 区分类型。
 */
#ifndef MO_RT_H
#define MO_RT_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef long MoInt;

typedef struct MoStr {
	MoInt len;
	char *s; /* NUL 结尾的 UTF-8 字节串 */
} MoStr;

typedef struct MoList {
	MoInt len;
	MoInt cap;
	struct MoVal **items;
} MoList;

typedef struct MoVal MoVal;
typedef MoVal *(*MoCode)(MoVal **);

typedef struct MoFn {
	const char *name;
	MoCode code;
} MoFn;

struct MoVal {
	int tag; /* 0=nil 1=int 2=bool 3=str 4=list 5=fn */
	MoInt i;
	MoStr *s;
	MoList *l;
	MoFn *f;
};

/* ---------------- 值的构造 ---------------- */
MoVal *mo_nil(void);
MoVal *mo_int(MoInt i);
MoVal *mo_bool(int b);
MoVal *mo_str(const char *s, MoInt len);
MoVal *mo_str_c(const char *s);
MoVal *mo_list_new(void);
MoVal *mo_fn(MoCode code, const char *name);

void mo_list_push(MoVal *l, MoVal *v);
MoVal *mo_list_pop(MoVal *l);
MoVal *mo_list_get(MoVal *l, MoInt i); /* 支持负索引 */
MoVal *mo_list_slice(MoVal *l, MoInt lo, MoInt hi);
MoVal *mo_list_concat(MoVal *a, MoVal *b);

MoVal *mo_str_concat(MoVal *a, MoVal *b);
MoVal *mo_index(MoVal *base, MoInt i);
MoVal *mo_slice(MoVal *base, MoInt lo, MoInt hi);
MoVal *mo_slice_to_end(MoVal *base, MoInt lo);
MoVal *mo_list_of(long n, ...);
MoVal *mo_builtin_val(const char *name);
MoVal *mo_str_slice(MoVal *a, MoInt lo, MoInt hi);
MoVal *mo_substr(MoVal *s, MoInt i, MoInt j);
MoVal *mo_substr2(MoVal *s, MoVal *i);
MoVal *mo_substr3(MoVal *s, MoVal *i, MoVal *j);
MoVal *mo_str_index(MoVal *s, MoInt i);

int mo_truthy(MoVal *v);
int mo_equal(MoVal *a, MoVal *b);
MoStr *mo_to_str(MoVal *v); /* 值的文本表示 */
const char *mo_type_name(MoVal *v);
MoVal *mo_call(MoVal *f, MoVal **args, long n);

MoVal *mo_bi_len(MoVal *x);
MoVal *mo_bi_ord(MoVal *s);
MoVal *mo_bi_chr(MoInt i);
MoVal *mo_bi_int(MoVal *x);
MoVal *mo_bi_type(MoVal *x);
MoVal *mo_bi_str(MoVal *x);
MoVal *mo_bi_abs(MoVal *x);
MoVal *mo_bi_range(MoInt a, MoInt b, MoInt step);
MoVal *mo_bi_split(MoVal *s, MoVal *sep);
MoVal *mo_bi_join(MoVal *l, MoVal *sep);
MoVal *mo_bi_read_file(MoVal *p);
MoVal *mo_bi_write_file(MoVal *p, MoVal *s);
MoVal *mo_bi_env(MoVal *p);
MoVal *mo_bi_args(void);
MoVal *mo_bi_clock(void);
MoVal *mo_bi_exit(MoVal *code);
MoVal *mo_bi_print(MoVal **args, long n);
void mo_args_set(int argc, char **argv);

/* 错误 */
void mo_err(const char *msg);
void mo_err_loc(const char *file, int line, int col, const char *msg);
#define MO_ERR(msg) mo_err(msg)

/* 字符串拼接辅助：返回 MoStr* 里面的 char*（NUL 结尾） */
const char *mo_cstr(MoVal *v);

#endif /* MO_RT_H */
