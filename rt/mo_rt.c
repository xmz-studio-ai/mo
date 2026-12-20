/*
 * mo_rt.c -- 墨 (Mo) 编译目标运行时（C99）
 */
#include "mo_rt.h"

#include <time.h>
#include <stdarg.h>

static MoVal *V(int tag)
{
	MoVal *v = (MoVal *)calloc(1, sizeof(MoVal));
	if (!v) {
		fprintf(stderr, "mo: out of memory\n");
		exit(70);
	}
	v->tag = tag;
	return v;
}

MoVal *mo_nil(void) { return V(0); }
MoVal *mo_int(MoInt i)
{
	MoVal *v = V(1);
	v->i = i;
	return v;
}
MoVal *mo_bool(int b)
{
	MoVal *v = V(2);
	v->i = b ? 1 : 0;
	return v;
}
MoVal *mo_str(const char *s, MoInt len)
{
	MoVal *v = V(3);
	MoStr *m = (MoStr *)calloc(1, sizeof(MoStr));
	m->len = len;
	m->s = (char *)malloc((size_t)len + 1);
	if (len)
		memcpy(m->s, s, (size_t)len);
	m->s[len] = 0;
	v->s = m;
	return v;
}
MoVal *mo_str_c(const char *s) { return mo_str(s, (MoInt)strlen(s)); }
MoVal *mo_list_new(void)
{
	MoVal *v = V(4);
	MoList *l = (MoList *)calloc(1, sizeof(MoList));
	l->cap = 8;
	l->len = 0;
	l->items = (MoVal **)malloc(sizeof(MoVal *) * (size_t)l->cap);
	v->l = l;
	return v;
}
MoVal *mo_fn(MoCode code, const char *name)
{
	MoVal *v = V(5);
	MoFn *f = (MoFn *)calloc(1, sizeof(MoFn));
	f->code = code;
	f->name = name;
	v->f = f;
	return v;
}

void mo_list_push(MoVal *l, MoVal *v)
{
	MoList *m = l->l;
	if (m->len >= m->cap) {
		m->cap *= 2;
		m->items = (MoVal **)realloc(m->items, sizeof(MoVal *) * (size_t)m->cap);
	}
	m->items[m->len++] = v;
}

MoVal *mo_list_pop(MoVal *l)
{
	MoList *m = l->l;
	if (m->len <= 0)
		mo_err("pop() on empty list");
	return m->items[--m->len];
}

static MoInt norm_index(MoInt i, MoInt n)
{
	if (i < 0)
		i += n;
	if (i < 0 || i >= n)
		mo_err("index out of range");
	return i;
}

MoVal *mo_list_get(MoVal *l, MoInt i)
{
	MoList *m = l->l;
	i = norm_index(i, m->len);
	return m->items[i];
}

MoVal *mo_list_slice(MoVal *l, MoInt lo, MoInt hi)
{
	MoList *m = l->l;
	MoVal *out = mo_list_new();
	if (lo < 0)
		lo += m->len;
	if (hi < 0)
		hi += m->len;
	if (lo < 0)
		lo = 0;
	if (hi > m->len)
		hi = m->len;
	if (hi < lo)
		hi = lo;
	for (MoInt i = lo; i < hi; i++)
		mo_list_push(out, m->items[i]);
	return out;
}

MoVal *mo_list_concat(MoVal *a, MoVal *b)
{
	MoVal *out = mo_list_new();
	for (MoInt i = 0; i < a->l->len; i++)
		mo_list_push(out, a->l->items[i]);
	for (MoInt i = 0; i < b->l->len; i++)
		mo_list_push(out, b->l->items[i]);
	return out;
}

MoVal *mo_index(MoVal *base, MoInt i)
{
	if (base->tag == 3)
		return mo_str_index(base, i);
	if (base->tag == 4)
		return mo_list_get(base, i);
	mo_err("cannot index this type");
	return mo_nil();
}

MoVal *mo_slice(MoVal *base, MoInt lo, MoInt hi)
{
	if (base->tag == 3)
		return mo_str_slice(base, lo, hi);
	if (base->tag == 4)
		return mo_list_slice(base, lo, hi);
	mo_err("cannot slice this type");
	return mo_nil();
}

MoVal *mo_slice_to_end(MoVal *base, MoInt lo)
{
	MoInt n = base->tag == 3 ? base->s->len : base->l->len;
	return mo_slice(base, lo, n);
}

MoVal *mo_list_of(long n, ...)
{
	MoVal *l = mo_list_new();
	va_list ap;
	va_start(ap, n);
	for (long i = 0; i < n; i++)
		mo_list_push(l, va_arg(ap, MoVal *));
	va_end(ap);
	return l;
}

MoVal *mo_str_concat(MoVal *a, MoVal *b)
{
	MoInt n = a->s->len + b->s->len;
	char *buf = (char *)malloc((size_t)n + 1);
	memcpy(buf, a->s->s, (size_t)a->s->len);
	memcpy(buf + a->s->len, b->s->s, (size_t)b->s->len);
	buf[n] = 0;
	MoVal *v = mo_str(buf, n);
	free(buf);
	return v;
}

MoVal *mo_str_slice(MoVal *s, MoInt lo, MoInt hi)
{
	MoStr *m = s->s;
	if (lo < 0)
		lo += m->len;
	if (hi < 0)
		hi += m->len;
	if (lo < 0)
		lo = 0;
	if (hi > m->len)
		hi = m->len;
	if (hi < lo)
		hi = lo;
	return mo_str(m->s + lo, hi - lo);
}

MoVal *mo_substr(MoVal *s, MoInt i, MoInt j) { return mo_str_slice(s, i, j); }
MoVal *mo_substr2(MoVal *s, MoVal *i) { return mo_str_slice(s, i->i, s->s->len); }
MoVal *mo_substr3(MoVal *s, MoVal *i, MoVal *j) { return mo_str_slice(s, i->i, j->i); }

MoVal *mo_str_index(MoVal *s, MoInt i)
{
	MoStr *m = s->s;
	i = norm_index(i, m->len);
	return mo_str(m->s + i, 1);
}

int mo_truthy(MoVal *v)
{
	switch (v->tag) {
	case 0: return 0;
	case 1: return v->i != 0;
	case 2: return v->i != 0;
	case 3: return v->s->len > 0;
	case 4: return v->l->len > 0;
	case 5: return 1;
	}
	return 0;
}

MoStr *mo_to_str(MoVal *v)
{
	MoStr *m = (MoStr *)calloc(1, sizeof(MoStr));
	switch (v->tag) {
	case 0:
		m->s = (char *)malloc(4);
		strcpy(m->s, "nil");
		m->len = 3;
		break;
	case 1: {
		char *p = (char *)malloc(32);
		snprintf(p, 32, "%ld", (long)v->i);
		m->s = p;
		m->len = (MoInt)strlen(p);
		break;
	}
	case 2: {
		m->s = (char *)malloc(6);
		strcpy(m->s, v->i ? "true" : "false");
		m->len = v->i ? 4 : 5;
		break;
	}
	case 3:
		m->s = (char *)malloc((size_t)v->s->len + 1);
		memcpy(m->s, v->s->s, (size_t)v->s->len + 1);
		m->len = v->s->len;
		break;
	case 4: { /* [a, b] */
		size_t cap = 64, n = 0;
		char *buf = (char *)malloc(cap);
		buf[n++] = '[';
		for (MoInt i = 0; i < v->l->len; i++) {
			if (i) {
				buf[n++] = ',';
				buf[n++] = ' ';
			}
			MoStr *e = mo_to_str(v->l->items[i]);
			int quoted = v->l->items[i]->tag == 3;
			if (quoted)
				buf[n++] = '"';
			while (n + e->len + 4 >= cap) {
				cap *= 2;
				buf = (char *)realloc(buf, cap);
			}
			memcpy(buf + n, e->s, (size_t)e->len);
			n += (size_t)e->len;
			if (quoted)
				buf[n++] = '"';
			free(e->s);
			free(e);
		}
		while (n + 2 >= cap) {
			cap *= 2;
			buf = (char *)realloc(buf, cap);
		}
		buf[n++] = ']';
		buf[n] = 0;
		m->s = buf;
		m->len = (MoInt)n;
		break;
	}
	case 5: {
		m->s = (char *)malloc(5);
		strcpy(m->s, "<fn>");
		m->len = 4;
		break;
	}
	}
	return m;
}

const char *mo_cstr(MoVal *v)
{
	MoStr *m = mo_to_str(v);
	char *p = m->s;
	free(m);
	return p;
}

int mo_equal(MoVal *a, MoVal *b)
{
	if (a->tag != b->tag)
		return 0;
	switch (a->tag) {
	case 0: return 1;
	case 1: return a->i == b->i;
	case 2: return a->i == b->i;
	case 3:
		return a->s->len == b->s->len &&
		       memcmp(a->s->s, b->s->s, (size_t)a->s->len) == 0;
	case 4: {
		if (a->l->len != b->l->len)
			return 0;
		for (MoInt i = 0; i < a->l->len; i++)
			if (!mo_equal(a->l->items[i], b->l->items[i]))
				return 0;
		return 1;
	}
	case 5: return a->f == b->f;
	}
	return 0;
}

const char *mo_type_name(MoVal *v)
{
	switch (v->tag) {
	case 0: return "nil";
	case 1: return "int";
	case 2: return "bool";
	case 3: return "string";
	case 4: return "list";
	case 5: return "function";
	}
	return "?";
}

void mo_err(const char *msg)
{
	fprintf(stderr, "mo: runtime error: %s\n", msg);
	exit(1);
}

void mo_err_loc(const char *file, int line, int col, const char *msg)
{
	fprintf(stderr, "%s:%d:%d: runtime error: %s\n", file, line, col, msg);
	exit(1);
}

/* ------------------------------- 调用 ------------------------------- */
MoVal *mo_call(MoVal *f, MoVal **args, long n)
{
	(void)n;
	if (!f || f->tag != 5)
		mo_err("value is not callable");
	return f->f->code(args);
}

/* ------------------------------- 内置 ------------------------------- */
MoVal *mo_bi_len(MoVal *x)
{
	if (x->tag == 3)
		return mo_int(x->s->len);
	if (x->tag == 4)
		return mo_int(x->l->len);
	mo_err("len() expects string or list");
	return mo_nil();
}

MoVal *mo_bi_ord(MoVal *s)
{
	if (s->tag != 3 || s->s->len < 1)
		mo_err("ord() expects a non-empty string");
	return mo_int((unsigned char)s->s->s[0]);
}

MoVal *mo_bi_chr(MoInt i)
{
	char c = (char)(i & 0xff);
	return mo_str(&c, 1);
}

MoVal *mo_bi_int(MoVal *x)
{
	if (x->tag == 1)
		return x;
	if (x->tag == 2)
		return mo_int(x->i);
	if (x->tag == 3) {
		char *end = NULL;
		long v = strtol(x->s->s, &end, 10);
		if (end == x->s->s)
			mo_err("int() cannot parse");
		return mo_int(v);
	}
	mo_err("int() expects int/bool/string");
	return mo_nil();
}

MoVal *mo_bi_type(MoVal *x) { return mo_str_c(mo_type_name(x)); }
MoVal *mo_bi_str(MoVal *x)
{
	MoStr *m = mo_to_str(x);
	MoVal *v = mo_str(m->s, m->len);
	free(m->s);
	free(m);
	return v;
}

MoVal *mo_bi_abs(MoVal *x)
{
	if (x->tag != 1)
		mo_err("abs() expects an integer");
	return mo_int(x->i < 0 ? -x->i : x->i);
}

MoVal *mo_bi_range(MoInt a, MoInt b, MoInt step)
{
	MoVal *l = mo_list_new();
	if (step == 0)
		mo_err("range() step cannot be 0");
	if (step > 0)
		for (MoInt i = a; i < b; i += step)
			mo_list_push(l, mo_int(i));
	else
		for (MoInt i = a; i > b; i += step)
			mo_list_push(l, mo_int(i));
	return l;
}

MoVal *mo_bi_split(MoVal *s, MoVal *sep)
{
	if (s->tag != 3 || sep->tag != 3)
		mo_err("split() expects (string, string)");
	MoVal *out = mo_list_new();
	const char *p = s->s->s;
	const char *end = p + s->s->len;
	const char *q = sep->s->s;
	MoInt qn = sep->s->len;
	if (qn == 0) {
		for (; p < end; p++)
			mo_list_push(out, mo_str(p, 1));
		return out;
	}
	const char *start = p;
	while (1) {
		const char *f = NULL;
		for (const char *k = p; k + qn <= end; k++) {
			if (memcmp(k, q, (size_t)qn) == 0) {
				f = k;
				break;
			}
		}
		if (!f) {
			mo_list_push(out, mo_str(start, end - start));
			break;
		}
		mo_list_push(out, mo_str(start, f - start));
		start = f + qn;
		p = start;
	}
	return out;
}

MoVal *mo_bi_join(MoVal *l, MoVal *sep)
{
	if (l->tag != 4 || sep->tag != 3)
		mo_err("join() expects (list, string)");
	MoVal *acc = mo_str_c("");
	for (MoInt i = 0; i < l->l->len; i++) {
		if (i)
			acc = mo_str_concat(acc, sep);
		acc = mo_str_concat(acc, mo_bi_str(l->l->items[i]));
	}
	return acc;
}

MoVal *mo_bi_read_file(MoVal *p)
{
	if (p->tag != 3)
		mo_err("read_file() expects a string");
	FILE *f = fopen(p->s->s, "rb");
	if (!f)
		mo_err("cannot open file");
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *buf = (char *)malloc((size_t)n + 1);
	if (n > 0)
		fread(buf, 1, (size_t)n, f);
	buf[n] = 0;
	fclose(f);
	MoVal *v = mo_str(buf, n);
	free(buf);
	return v;
}

MoVal *mo_bi_write_file(MoVal *p, MoVal *s)
{
	if (p->tag != 3 || s->tag != 3)
		mo_err("write_file() expects (string, string)");
	FILE *f = fopen(p->s->s, "wb");
	if (!f)
		mo_err("cannot write file");
	if (s->s->len)
		fwrite(s->s->s, 1, (size_t)s->s->len, f);
	fclose(f);
	return mo_nil();
}

MoVal *mo_bi_env(MoVal *p)
{
	if (p->tag != 3)
		mo_err("env() expects a string");
	const char *e = getenv(p->s->s);
	if (!e)
		return mo_nil();
	return mo_str_c(e);
}

static MoVal *g_args = NULL;
void mo_args_set(int argc, char **argv)
{
	g_args = mo_list_new();
	for (int i = 0; i < argc; i++)
		mo_list_push(g_args, mo_str_c(argv[i]));
}
MoVal *mo_bi_args(void) { return g_args ? g_args : mo_list_new(); }

MoVal *mo_bi_clock(void)
{
	return mo_int((MoInt)(clock() / (CLOCKS_PER_SEC / 1000)));
}

MoVal *mo_bi_exit(MoVal *c)
{
	exit(c->tag == 1 ? (int)c->i : 0);
}

MoVal *mo_bi_print(MoVal **args, long n)
{
	for (long i = 0; i < n; i++) {
		if (i)
			fputc(' ', stdout);
		MoStr *m = mo_to_str(args[i]);
		fwrite(m->s, 1, (size_t)m->len, stdout);
		free(m->s);
		free(m);
	}
	fputc('\n', stdout);
	return mo_nil();
}

/* --------------------- 内置函数作为第一类值 --------------------- */
/* 每个 wrapper 忽略参数数组里的额外元素，按 Mo 的调用约定取值 */
static MoVal *w_len(MoVal **a) { return mo_bi_len(a[0]); }
static MoVal *w_str(MoVal **a) { return mo_bi_str(a[0]); }
static MoVal *w_int(MoVal **a) { return mo_bi_int(a[0]); }
static MoVal *w_type(MoVal **a) { return mo_bi_type(a[0]); }
static MoVal *w_ord(MoVal **a) { return mo_bi_ord(a[0]); }
static MoVal *w_chr(MoVal **a) { return mo_bi_chr(a[0]->i); }
static MoVal *w_abs(MoVal **a) { return mo_bi_abs(a[0]); }
static MoVal *w_pop(MoVal **a) { return mo_list_pop(a[0]); }
static MoVal *w_clock(MoVal **a) { (void)a; return mo_bi_clock(); }
static MoVal *w_args(MoVal **a) { (void)a; return mo_bi_args(); }

MoVal *mo_builtin_val(const char *name)
{
	if (!strcmp(name, "len")) return mo_fn(w_len, "len");
	if (!strcmp(name, "str")) return mo_fn(w_str, "str");
	if (!strcmp(name, "int")) return mo_fn(w_int, "int");
	if (!strcmp(name, "type")) return mo_fn(w_type, "type");
	if (!strcmp(name, "ord")) return mo_fn(w_ord, "ord");
	if (!strcmp(name, "chr")) return mo_fn(w_chr, "chr");
	if (!strcmp(name, "abs")) return mo_fn(w_abs, "abs");
	if (!strcmp(name, "pop")) return mo_fn(w_pop, "pop");
	if (!strcmp(name, "clock")) return mo_fn(w_clock, "clock");
	if (!strcmp(name, "args")) return mo_fn(w_args, "args");
	return mo_nil();
}
