/*
 * vm.cpp -- 墨 (Mo) 树遍历求值器
 *
 * 作用域：Scope 链，变量用 Binding 数组。
 * 闭包：FuncVal::captured 指向定义时的 Scope，函数定义先绑定名字再取 scope，
 *       所以递归可用。
 * 控制流：Flow{ NORMAL, BREAK, CONTINUE, RETURN, ERROR }。
 */
#include "vm.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace mo {

namespace {

enum FlowKind { F_NORMAL = 0, F_BREAK, F_CONTINUE, F_RETURN, F_ERROR };

struct Flow {
	FlowKind k = F_NORMAL;
	Value v;
};

/* ---------------------------------------------------------------
 * 值构造
 * --------------------------------------------------------------- */
Value v_nil()
{
	Value v;
	v.kind = VK::Nil;
	return v;
}

Value v_int(long i)
{
	Value v;
	v.kind = VK::Int;
	v.i = i;
	return v;
}

Value v_bool(bool b)
{
	Value v;
	v.kind = VK::Bool;
	v.b = b;
	return v;
}

Value v_str(const std::string &s)
{
	Value v;
	v.kind = VK::Str;
	v.s = (std::string *)arena_alloc(sizeof(std::string));
	new (v.s) std::string(s);
	return v;
}

Value v_func(FuncVal *f)
{
	Value v;
	v.kind = VK::Func;
	v.fn = f;
	return v;
}

Value v_list()
{
	Value v;
	v.kind = VK::List;
	v.list = (ListVal *)arena_alloc(sizeof(ListVal));
	new (v.list) ListVal();
	v.list->items = (std::vector<Value> *)arena_alloc(sizeof(std::vector<Value>));
	new (v.list->items) std::vector<Value>();
	return v;
}

/* ---------------------------------------------------------------
 * 运行时错误 / 类型名 / 转字符串 / 真值
 * --------------------------------------------------------------- */
void rt_error(Interp &it, const Loc &loc, const std::string &msg)
{
	if (it.failed)
		return;
	it.failed = true;
	it.status = 1;
	diag(loc, "runtime error", "%s", msg.c_str());
}

std::string type_name(const Value &v)
{
	switch (v.kind) {
	case VK::Nil: return "nil";
	case VK::Int: return "int";
	case VK::Bool: return "bool";
	case VK::Str: return "string";
	case VK::Func: return "function";
	case VK::List: return "list";
	}
	return "?";
}

std::string to_string(const Value &v)
{
	switch (v.kind) {
	case VK::Nil: return "nil";
	case VK::Int: {
		char buf[32];
		long_to_str(v.i, buf, sizeof buf);
		return std::string(buf);
	}
	case VK::Bool: return v.b ? "true" : "false";
	case VK::Str: return v.s ? *v.s : "";
	case VK::Func: return "<fn>";
	case VK::List: {
		std::string out = "[";
		if (v.list && v.list->items) {
			for (size_t i = 0; i < v.list->items->size(); i++) {
				if (i)
					out += ", ";
				Value &e = (*v.list->items)[i];
				if (e.kind == VK::Str)
					out += "\"" + *e.s + "\"";
				else
					out += to_string(e);
			}
		}
		out += "]";
		return out;
	}
	}
	return "?";
}

bool truthy(const Value &v)
{
	switch (v.kind) {
	case VK::Nil: return false;
	case VK::Int: return v.i != 0;
	case VK::Bool: return v.b;
	case VK::Str: return v.s && !v.s->empty();
	case VK::Func: return true;
	case VK::List: return v.list && v.list->items && !v.list->items->empty();
	}
	return false;
}

bool is_equal(const Value &x, const Value &y)
{
	if (x.kind != y.kind)
		return false;
	switch (x.kind) {
	case VK::Nil: return true;
	case VK::Int: return x.i == y.i;
	case VK::Bool: return x.b == y.b;
	case VK::Str: return (x.s ? *x.s : "") == (y.s ? *y.s : "");
	case VK::Func: return x.fn == y.fn;
	case VK::List: return x.list == y.list;
	}
	return false;
}

/* ---------------------------------------------------------------
 * 作用域
 * --------------------------------------------------------------- */
Scope *scope_new(Scope *parent)
{
	Scope *s = (Scope *)arena_alloc(sizeof(Scope));
	new (s) Scope();
	s->parent = parent;
	s->vars = (std::vector<Binding> *)arena_alloc(sizeof(std::vector<Binding>));
	new (s->vars) std::vector<Binding>();
	return s;
}

Binding *scope_find_local(Scope *s, const std::string &name)
{
	for (int i = (int)s->vars->size() - 1; i >= 0; i--)
		if ((*s->vars)[i].name == name)
			return &(*s->vars)[i];
	return nullptr;
}

Binding *scope_find(Scope *s, const std::string &name)
{
	for (Scope *p = s; p; p = p->parent) {
		Binding *b = scope_find_local(p, name);
		if (b)
			return b;
	}
	return nullptr;
}

Binding *scope_define(Scope *s, const std::string &name, const Value &v)
{
	Binding *ex = scope_find_local(s, name);
	if (ex) {
		ex->v = v;
		return ex;
	}
	s->vars->push_back(Binding{name, v});
	return &s->vars->back();
}

/* ---------------------------------------------------------------
 * 前向声明
 * --------------------------------------------------------------- */
Value eval(Interp &it, Expr *e);
Flow exec_stmt(Interp &it, Stmt *s);
Value call_value(Interp &it, const Loc &loc, const Value &callee,
                 const std::vector<Value> &argv);
Value compound(Interp &it, const Loc &loc, Tok op, Value old, const Value &v);

/* ---------------------------------------------------------------
 * 内置函数
 * --------------------------------------------------------------- */
struct Builtin {
	const char *name;
	int id;
};

enum {
	BI_LEN = 1,
	BI_STR,
	BI_INT,
	BI_PRINT,
	BI_TYPE,
	BI_PUSH,
	BI_POP,
	BI_RANGE,
	BI_EXIT,
	BI_ASSERT,
	BI_CLOCK,
	BI_SUBSTR,
	BI_ORD,
	BI_CHR,
	BI_SPLIT,
	BI_JOIN,
	BI_ABS,
	BI_MAX,
	BI_MIN,
	BI_ARGS,
	BI_READ,
	BI_WRITE,
	BI_ENV
};

const Builtin kBuiltins[] = {
    {"len", BI_LEN},     {"str", BI_STR},     {"int", BI_INT},
    {"print", BI_PRINT}, {"type", BI_TYPE},   {"push", BI_PUSH},
    {"pop", BI_POP},     {"range", BI_RANGE}, {"exit", BI_EXIT},
    {"assert", BI_ASSERT}, {"clock", BI_CLOCK}, {"substr", BI_SUBSTR},
    {"ord", BI_ORD},     {"chr", BI_CHR},     {"split", BI_SPLIT},
    {"join", BI_JOIN},   {"abs", BI_ABS},     {"max", BI_MAX},
    {"min", BI_MIN},     {"args", BI_ARGS},
    {"read_file", BI_READ}, {"write_file", BI_WRITE}, {"env", BI_ENV},
    {nullptr, 0},
};

int builtin_id(const std::string &name)
{
	for (int i = 0; kBuiltins[i].name; i++)
		if (name == kBuiltins[i].name)
			return kBuiltins[i].id;
	return 0;
}

Value call_builtin(Interp &it, const Loc &loc, int id,
                   const std::vector<Value> &a)
{
	auto need = [&](size_t n) -> bool {
		if (a.size() != n) {
			char buf[128];
			snprintf(buf, sizeof buf, "expects %zu argument(s), got %zu", n,
			         a.size());
			rt_error(it, loc, buf);
			return false;
		}
		return true;
	};

	switch (id) {
	case BI_LEN: {
		if (!need(1))
			return v_nil();
		if (a[0].kind == VK::Str)
			return v_int((long)(a[0].s ? a[0].s->size() : 0));
		if (a[0].kind == VK::List)
			return v_int((long)(a[0].list && a[0].list->items
			                        ? a[0].list->items->size()
			                        : 0));
		rt_error(it, loc, "len() expects a string or list, got " + type_name(a[0]));
		return v_nil();
	}
	case BI_STR:
		if (!need(1))
			return v_nil();
		return v_str(to_string(a[0]));
	case BI_INT: {
		if (!need(1))
			return v_nil();
		if (a[0].kind == VK::Int)
			return a[0];
		if (a[0].kind == VK::Bool)
			return v_int(a[0].b ? 1 : 0);
		if (a[0].kind == VK::Str) {
			const char *s = a[0].s ? a[0].s->c_str() : "";
			char *end = nullptr;
			long v = strtol(s, &end, 10);
			if (end == s || *end != '\0') {
				rt_error(it, loc, "int() cannot parse '" + std::string(s) + "'");
				return v_nil();
			}
			return v_int(v);
		}
		rt_error(it, loc, "int() expects int, bool or string");
		return v_nil();
	}
	case BI_PRINT: {
		std::string out;
		for (size_t i = 0; i < a.size(); i++) {
			if (i)
				out += " ";
			out += to_string(a[i]);
		}
		printf("%s\n", out.c_str());
		return v_nil();
	}
	case BI_TYPE:
		if (!need(1))
			return v_nil();
		return v_str(type_name(a[0]));
	case BI_PUSH: {
		if (a.size() != 2) {
			rt_error(it, loc, "push() expects 2 arguments (list, value)");
			return v_nil();
		}
		if (a[0].kind != VK::List) {
			rt_error(it, loc, "push() expects a list as first argument");
			return v_nil();
		}
		a[0].list->items->push_back(a[1]);
		return a[0];
	}
	case BI_POP: {
		if (!need(1))
			return v_nil();
		if (a[0].kind != VK::List) {
			rt_error(it, loc, "pop() expects a list");
			return v_nil();
		}
		if (a[0].list->items->empty()) {
			rt_error(it, loc, "pop() on empty list");
			return v_nil();
		}
		Value v = a[0].list->items->back();
		a[0].list->items->pop_back();
		return v;
	}
	case BI_RANGE: {
		if (a.size() < 1 || a.size() > 3) {
			rt_error(it, loc, "range() expects 1 to 3 integer arguments");
			return v_nil();
		}
		for (const Value &v : a) {
			if (v.kind != VK::Int) {
				rt_error(it, loc, "range() expects integer arguments");
				return v_nil();
			}
		}
		long start = 0, stop = 0, step = 1;
		if (a.size() == 1)
			stop = a[0].i;
		else if (a.size() == 2) {
			start = a[0].i;
			stop = a[1].i;
		} else {
			start = a[0].i;
			stop = a[1].i;
			step = a[2].i;
		}
		if (step == 0) {
			rt_error(it, loc, "range() step cannot be 0");
			return v_nil();
		}
		Value l = v_list();
		if (step > 0) {
			for (long x = start; x < stop; x += step)
				l.list->items->push_back(v_int(x));
		} else {
			for (long x = start; x > stop; x += step)
				l.list->items->push_back(v_int(x));
		}
		return l;
	}
	case BI_EXIT:
		if (!need(1))
			return v_nil();
		if (a[0].kind != VK::Int) {
			rt_error(it, loc, "exit() expects an integer");
			return v_nil();
		}
		exit((int)a[0].i);
	case BI_ASSERT: {
		if (a.empty()) {
			rt_error(it, loc, "assert() expects at least 1 argument");
			return v_nil();
		}
		if (!truthy(a[0])) {
			std::string msg = "assertion failed";
			if (a.size() >= 2 && a[1].kind == VK::Str && a[1].s)
				msg += ": " + *a[1].s;
			rt_error(it, loc, msg);
		}
		return v_nil();
	}
	case BI_CLOCK:
		return v_int((long)(clock() / (CLOCKS_PER_SEC / 1000)));
	case BI_SUBSTR: {
		if (a.size() != 2 && a.size() != 3) {
			rt_error(it, loc, "substr() expects 2 or 3 arguments");
			return v_nil();
		}
		if (a[0].kind != VK::Str || a[1].kind != VK::Int) {
			rt_error(it, loc, "substr() expects (string, int[, int])");
			return v_nil();
		}
		const std::string &s = *a[0].s;
		long i = a[1].i;
		long j = a.size() == 3 ? a[2].i : (long)s.size();
		if (i < 0)
			i = 0;
		if (j > (long)s.size())
			j = (long)s.size();
		if (i > j)
			i = j;
		return v_str(s.substr((size_t)i, (size_t)(j - i)));
	}
	case BI_ORD: {
		if (!need(1))
			return v_nil();
		if (a[0].kind != VK::Str || !a[0].s || a[0].s->empty()) {
			rt_error(it, loc, "ord() expects a non-empty string");
			return v_nil();
		}
		return v_int((unsigned char)(*a[0].s)[0]);
	}
	case BI_CHR: {
		if (!need(1))
			return v_nil();
		if (a[0].kind != VK::Int) {
			rt_error(it, loc, "chr() expects an integer");
			return v_nil();
		}
		std::string s(1, (char)(a[0].i & 0xff));
		return v_str(s);
	}
	case BI_SPLIT: {
		if (!need(2))
			return v_nil();
		if (a[0].kind != VK::Str || a[1].kind != VK::Str) {
			rt_error(it, loc, "split() expects (string, string)");
			return v_nil();
		}
		const std::string &s = *a[0].s;
		const std::string &sep = *a[1].s;
		Value l = v_list();
		if (sep.empty()) {
			for (char c : s)
				l.list->items->push_back(v_str(std::string(1, c)));
			return l;
		}
		size_t pos = 0;
		while (true) {
			size_t f = s.find(sep, pos);
			if (f == std::string::npos) {
				l.list->items->push_back(v_str(s.substr(pos)));
				break;
			}
			l.list->items->push_back(v_str(s.substr(pos, f - pos)));
			pos = f + sep.size();
		}
		return l;
	}
	case BI_JOIN: {
		if (a.size() != 2) {
			rt_error(it, loc, "join() expects (list, string)");
			return v_nil();
		}
		if (a[0].kind != VK::List || a[1].kind != VK::Str) {
			rt_error(it, loc, "join() expects (list, string)");
			return v_nil();
		}
		std::string out;
		const std::vector<Value> &items = *a[0].list->items;
		for (size_t i = 0; i < items.size(); i++) {
			if (i)
				out += *a[1].s;
			out += to_string(items[i]);
		}
		return v_str(out);
	}
	case BI_ABS:
		if (!need(1))
			return v_nil();
		if (a[0].kind != VK::Int) {
			rt_error(it, loc, "abs() expects an integer");
			return v_nil();
		}
		return v_int(a[0].i < 0 ? -a[0].i : a[0].i);
	case BI_MAX: {
		if (a.empty()) {
			rt_error(it, loc, "max() expects at least 1 argument");
			return v_nil();
		}
		Value best = a[0];
		for (size_t i = 1; i < a.size(); i++) {
			if (best.kind != VK::Int || a[i].kind != VK::Int) {
				rt_error(it, loc, "max() expects integers");
				return v_nil();
			}
			if (a[i].i > best.i)
				best = a[i];
		}
		return best;
	}
	case BI_MIN: {
		if (a.empty()) {
			rt_error(it, loc, "min() expects at least 1 argument");
			return v_nil();
		}
		Value best = a[0];
		for (size_t i = 1; i < a.size(); i++) {
			if (best.kind != VK::Int || a[i].kind != VK::Int) {
				rt_error(it, loc, "min() expects integers");
				return v_nil();
			}
			if (a[i].i < best.i)
				best = a[i];
		}
		return best;
	}
	case BI_ARGS: {
		if (!need(0))
			return v_nil();
		Binding *b = scope_find(it.global, "$argv");
		if (b)
			return b->v;
		return v_list();
	}
	case BI_READ: {
		if (!need(1))
			return v_nil();
		if (a[0].kind != VK::Str || !a[0].s) {
			rt_error(it, loc, "read_file() expects a string path");
			return v_nil();
		}
		FILE *f = fopen(a[0].s->c_str(), "rb");
		if (!f) {
			rt_error(it, loc, "cannot open file: " + *a[0].s);
			return v_nil();
		}
		std::string data;
		char buf[4096];
		size_t n;
		while ((n = fread(buf, 1, sizeof buf, f)) > 0)
			data.append(buf, n);
		fclose(f);
		return v_str(data);
	}
	case BI_WRITE: {
		if (!need(2))
			return v_nil();
		if (a[0].kind != VK::Str || a[1].kind != VK::Str) {
			rt_error(it, loc, "write_file() expects (string, string)");
			return v_nil();
		}
		FILE *f = fopen(a[0].s->c_str(), "wb");
		if (!f) {
			rt_error(it, loc, "cannot write file: " + *a[0].s);
			return v_nil();
		}
		fwrite(a[1].s->data(), 1, a[1].s->size(), f);
		fclose(f);
		return v_nil();
	}
	case BI_ENV: {
		/* env(name) 读环境变量，找不到返回 nil */
		if (!need(1))
			return v_nil();
		if (a[0].kind != VK::Str || !a[0].s) {
			rt_error(it, loc, "env() expects a string");
			return v_nil();
		}
		const char *e = getenv(a[0].s->c_str());
		if (!e)
			return v_nil();
		return v_str(e);
	}
	default:
		break;
	}
	rt_error(it, loc, "unknown builtin");
	return v_nil();
}

/* ---------------------------------------------------------------
 * 函数调用
 * --------------------------------------------------------------- */
Value call_user(Interp &it, const Loc &loc, FuncVal *fn,
                const std::vector<Value> &argv)
{
	if (argv.size() != fn->params.size()) {
		char buf[192];
		if (fn->name.empty())
			snprintf(buf, sizeof buf, "function expects %zu argument(s), got %zu",
			         fn->params.size(), argv.size());
		else
			snprintf(buf, sizeof buf,
			         "function '%s' expects %zu argument(s), got %zu",
			         fn->name.c_str(), fn->params.size(), argv.size());
		rt_error(it, loc, buf);
		return v_nil();
	}
	if (it.depth > 400) {
		rt_error(it, loc, "stack overflow (recursion too deep)");
		return v_nil();
	}
	Scope *call = scope_new(fn->captured);
	it.depth++;
	for (size_t i = 0; i < fn->params.size(); i++)
		scope_define(call, fn->params[i], argv[i]);

	/* 参数缺省 / 函数体为空 => nil */
	Scope *saved = it.global;
	it.global = call;
	Flow fl;
	for (Stmt *st : fn->body) {
		fl = exec_stmt(it, st);
		if (it.failed)
			break;
		if (fl.k != F_NORMAL)
			break;
	}
	it.global = saved;
	it.depth--;
	if (it.failed)
		return v_nil();
	return fl.k == F_RETURN ? fl.v : v_nil();
}

Value call_value(Interp &it, const Loc &loc, const Value &callee,
                 const std::vector<Value> &argv)
{
	if (callee.kind == VK::Func && callee.fn) {
		if (callee.fn->builtin)
			return call_builtin(it, loc, callee.fn->builtin, argv);
		return call_user(it, loc, callee.fn, argv);
	}
	rt_error(it, loc, "value of type " + type_name(callee) + " is not callable");
	return v_nil();
}

/* ---------------------------------------------------------------
 * 二元运算
 * --------------------------------------------------------------- */
Value eval_bin(Interp &it, Expr *e)
{
	/* 短路逻辑 */
	if (e->op == Tok::OpAnd) {
		Value l = eval(it, e->a);
		if (it.failed)
			return v_nil();
		if (!truthy(l))
			return v_bool(false);
		Value r = eval(it, e->b);
		if (it.failed)
			return v_nil();
		return v_bool(truthy(r));
	}
	if (e->op == Tok::OpOr) {
		Value l = eval(it, e->a);
		if (it.failed)
			return v_nil();
		if (truthy(l))
			return v_bool(true);
		Value r = eval(it, e->b);
		if (it.failed)
			return v_nil();
		return v_bool(truthy(r));
	}

	Value l = eval(it, e->a);
	if (it.failed)
		return v_nil();
	Value r = eval(it, e->b);
	if (it.failed)
		return v_nil();

	if (e->op == Tok::OpEq)
		return v_bool(is_equal(l, r));
	if (e->op == Tok::OpNe)
		return v_bool(!is_equal(l, r));

	/* 字符串 */
	if (l.kind == VK::Str && r.kind == VK::Str) {
		const std::string &a = *l.s, &b = *r.s;
		switch (e->op) {
		case Tok::OpPlus: return v_str(a + b);
		case Tok::OpLt: return v_bool(a < b);
		case Tok::OpLe: return v_bool(a <= b);
		case Tok::OpGt: return v_bool(a > b);
		case Tok::OpGe: return v_bool(a >= b);
		default: break;
		}
		rt_error(it, e->loc, "invalid operation on strings");
		return v_nil();
	}

	/* 列表拼接 */
	if (l.kind == VK::List && r.kind == VK::List && e->op == Tok::OpPlus) {
		Value out = v_list();
		for (const Value &x : *l.list->items)
			out.list->items->push_back(x);
		for (const Value &x : *r.list->items)
			out.list->items->push_back(x);
		return out;
	}

	if (l.kind != VK::Int || r.kind != VK::Int) {
		rt_error(it, e->loc,
		         "operator " + std::string(tok_name(e->op)) +
		             " requires integers, got " + type_name(l) + " and " +
		             type_name(r));
		return v_nil();
	}

	switch (e->op) {
	case Tok::OpPlus: return v_int(l.i + r.i);
	case Tok::OpMinus: return v_int(l.i - r.i);
	case Tok::OpStar: return v_int(l.i * r.i);
	case Tok::OpSlash:
		if (r.i == 0) {
			rt_error(it, e->loc, "division by zero");
			return v_nil();
		}
		return v_int(l.i / r.i);
	case Tok::OpPercent:
		if (r.i == 0) {
			rt_error(it, e->loc, "modulo by zero");
			return v_nil();
		}
		return v_int(l.i % r.i);
	case Tok::OpLt: return v_bool(l.i < r.i);
	case Tok::OpLe: return v_bool(l.i <= r.i);
	case Tok::OpGt: return v_bool(l.i > r.i);
	case Tok::OpGe: return v_bool(l.i >= r.i);
	default: break;
	}
	rt_error(it, e->loc, "unknown binary operator");
	return v_nil();
}

/* 复合赋值 */
Value compound(Interp &it, const Loc &loc, Tok op, Value old, const Value &v)
{
	if (old.kind == VK::Str && v.kind == VK::Str && op == Tok::OpPlusEq)
		return v_str(*old.s + *v.s);
	if (old.kind != VK::Int || v.kind != VK::Int) {
		rt_error(it, loc,
		         "compound assignment requires integers, got " +
		             type_name(old) + " and " + type_name(v));
		return v_nil();
	}
	switch (op) {
	case Tok::OpPlusEq: return v_int(old.i + v.i);
	case Tok::OpMinusEq: return v_int(old.i - v.i);
	case Tok::OpStarEq: return v_int(old.i * v.i);
	case Tok::OpSlashEq:
		if (v.i == 0) {
			rt_error(it, loc, "division by zero");
			return v_nil();
		}
		return v_int(old.i / v.i);
	case Tok::OpPercentEq:
		if (v.i == 0) {
			rt_error(it, loc, "modulo by zero");
			return v_nil();
		}
		return v_int(old.i % v.i);
	default: break;
	}
	rt_error(it, loc, "invalid compound assignment");
	return v_nil();
}

/* ---------------------------------------------------------------
 * 表达式求值
 * --------------------------------------------------------------- */
Value eval(Interp &it, Expr *e)
{
	if (!e)
		return v_nil();
	if (it.failed)
		return v_nil();
	switch (e->kind) {
	case Expr::Int: return v_int(e->ival);
	case Expr::Str: return v_str(e->sval);
	case Expr::True: return v_bool(true);
	case Expr::False: return v_bool(false);
	case Expr::Nil: return v_nil();
	case Expr::Var: {
		Binding *b = scope_find(it.global, e->name);
		if (!b) {
			rt_error(it, e->loc, "undefined variable '" + e->name + "'");
			return v_nil();
		}
		return b->v;
	}
	case Expr::Unary: {
		Value v = eval(it, e->a);
		if (it.failed)
			return v_nil();
		if (e->op == Tok::OpMinus) {
			if (v.kind != VK::Int) {
				rt_error(it, e->loc, "unary '-' requires an integer, got " +
				                         type_name(v));
				return v_nil();
			}
			return v_int(-v.i);
		}
		if (e->op == Tok::OpNot)
			return v_bool(!truthy(v));
		return v_nil();
	}
	case Expr::Binary:
		return eval_bin(it, e);
	case Expr::Assign: {
		Value v = eval(it, e->b);
		if (it.failed)
			return v_nil();
		Expr *t = e->a;
		if (t->kind == Expr::Var) {
			Binding *b = scope_find(it.global, t->name);
			if (!b) {
				if (e->op != Tok::OpAssign) {
					rt_error(it, e->loc, "undefined variable '" + t->name + "'");
					return v_nil();
				}
				scope_define(it.global, t->name, v);
				return v;
			}
			b->v = (e->op == Tok::OpAssign)
			           ? v
			           : compound(it, e->loc, e->op, b->v, v);
			return b->v;
		}
		if (t->kind == Expr::Index) {
			Value base = eval(it, t->a);
			if (it.failed)
				return v_nil();
			Value idx = eval(it, t->idx);
			if (it.failed)
				return v_nil();
			if (base.kind != VK::List) {
				rt_error(it, e->loc, "cannot index type " + type_name(base));
				return v_nil();
			}
			if (idx.kind != VK::Int) {
				rt_error(it, e->loc, "list index must be an integer");
				return v_nil();
			}
			long n = (long)base.list->items->size();
			long i = idx.i;
			if (i < 0)
				i += n;
			if (i < 0 || i >= n) {
				rt_error(it, e->loc, "index out of range");
				return v_nil();
			}
			Value &slot = (*base.list->items)[(size_t)i];
			slot = (e->op == Tok::OpAssign)
			           ? v
			           : compound(it, e->loc, e->op, slot, v);
			return slot;
		}
		rt_error(it, e->loc, "invalid assignment target");
		return v_nil();
	}
	case Expr::Index: {
		Value base = eval(it, e->a);
		if (it.failed)
			return v_nil();
		if (e->op == Tok::Colon) {
			/* 切片：base[idx:b] 。idx 可为 nullptr（缺省 0），b 可为 nullptr（缺省 len）*/
			long n = base.kind == VK::Str
			           ? (long)base.s->size()
			           : (base.kind == VK::List ? (long)base.list->items->size() : 0);
			if (base.kind != VK::Str && base.kind != VK::List) {
				rt_error(it, e->loc, "cannot slice type " + type_name(base));
				return v_nil();
			}
			long lo = 0, hi = n;
			if (e->idx) {
				Value v = eval(it, e->idx);
				if (it.failed)
					return v_nil();
				if (v.kind != VK::Int) {
					rt_error(it, e->loc, "slice bound must be an integer");
					return v_nil();
				}
				lo = v.i;
			}
			if (e->b) {
				Value v = eval(it, e->b);
				if (it.failed)
					return v_nil();
				if (v.kind != VK::Int) {
					rt_error(it, e->loc, "slice bound must be an integer");
					return v_nil();
				}
				hi = v.i;
			}
			if (lo < 0)
				lo += n;
			if (hi < 0)
				hi += n;
			if (lo < 0)
				lo = 0;
			if (hi > n)
				hi = n;
			if (hi < lo)
				hi = lo;
			if (base.kind == VK::Str)
				return v_str(base.s->substr((size_t)lo, (size_t)(hi - lo)));
			Value out = v_list();
			for (long k = lo; k < hi; k++)
				out.list->items->push_back((*base.list->items)[(size_t)k]);
			return out;
		}
		Value idx = eval(it, e->idx);
		if (it.failed)
			return v_nil();
		if (base.kind == VK::List) {
			if (idx.kind != VK::Int) {
				rt_error(it, e->loc, "list index must be an integer");
				return v_nil();
			}
			long n = (long)base.list->items->size();
			long i = idx.i;
			if (i < 0)
				i += n;
			if (i < 0 || i >= n) {
				rt_error(it, e->loc, "index out of range");
				return v_nil();
			}
			return (*base.list->items)[(size_t)i];
		}
		if (base.kind == VK::Str) {
			if (idx.kind != VK::Int) {
				rt_error(it, e->loc, "string index must be an integer");
				return v_nil();
			}
			long n = (long)base.s->size();
			long i = idx.i;
			if (i < 0)
				i += n;
			if (i < 0 || i >= n) {
				rt_error(it, e->loc, "index out of range");
				return v_nil();
			}
			return v_str(std::string(1, (*base.s)[(size_t)i]));
		}
		rt_error(it, e->loc, "cannot index type " + type_name(base));
		return v_nil();
	}
	case Expr::List: {
		Value l = v_list();
		for (Expr *x : e->args) {
			Value v = eval(it, x);
			if (it.failed)
				return v_nil();
			l.list->items->push_back(v);
		}
		return l;
	}
	case Expr::Field: {
		rt_error(it, e->loc, "fields are not supported");
		return v_nil();
	}
	case Expr::Call: {
		std::vector<Value> argv;
		argv.reserve(e->args.size());
		Expr *callee_expr = e->a;
		if (callee_expr && callee_expr->kind == Expr::Var) {
			const std::string &nm = callee_expr->name;
			Binding *b = scope_find(it.global, nm);
			if (!b) {
				int bi = builtin_id(nm);
				if (bi) {
					for (Expr *ag : e->args) {
						argv.push_back(eval(it, ag));
						if (it.failed)
							return v_nil();
					}
					return call_builtin(it, e->loc, bi, argv);
				}
				rt_error(it, e->loc, "undefined function '" + nm + "'");
				return v_nil();
			}
			for (Expr *ag : e->args) {
				argv.push_back(eval(it, ag));
				if (it.failed)
					return v_nil();
			}
			return call_value(it, e->loc, b->v, argv);
		}
		Value cv = eval(it, callee_expr);
		if (it.failed)
			return v_nil();
		for (Expr *ag : e->args) {
			argv.push_back(eval(it, ag));
			if (it.failed)
				return v_nil();
		}
		return call_value(it, e->loc, cv, argv);
	}
	}
	return v_nil();
}

/* ---------------------------------------------------------------
 * 语句执行
 * --------------------------------------------------------------- */
Flow exec_stmt(Interp &it, Stmt *s)
{
	Flow ok;
	if (!s)
		return ok;
	if (it.failed) {
		ok.k = F_ERROR;
		return ok;
	}
	switch (s->kind) {
	case Stmt::ExprStmt:
		eval(it, s->expr);
		return ok;

	case Stmt::Print: {
		std::string out;
		if (s->expr) {
			Value v = eval(it, s->expr);
			if (it.failed) {
				ok.k = F_ERROR;
				return ok;
			}
			out += to_string(v);
		}
		for (Expr *e : s->args) {
			Value v = eval(it, e);
			if (it.failed) {
				ok.k = F_ERROR;
				return ok;
			}
			out += " ";
			out += to_string(v);
		}
		printf("%s\n", out.c_str());
		return ok;
	}

	case Stmt::Let: {
		Value v = s->expr ? eval(it, s->expr) : v_nil();
		if (it.failed) {
			ok.k = F_ERROR;
			return ok;
		}
		scope_define(it.global, s->name, v);
		return ok;
	}

	case Stmt::Fn: {
		FuncVal *fv = (FuncVal *)arena_alloc(sizeof(FuncVal));
		new (fv) FuncVal();
		fv->fn = s;
		fv->name = s->name;
		for (Expr *pe : s->params)
			fv->params.push_back(pe->name);
		fv->body = s->body;
		fv->captured = it.global;
		/* 先绑定名字再返回：支持递归（函数体里能看到自己的名字） */
		scope_define(it.global, s->name, v_func(fv));
		return ok;
	}

	case Stmt::Block: {
		Scope *saved = it.global;
		it.global = scope_new(saved);
		Flow fl;
		for (Stmt *st : s->body) {
			fl = exec_stmt(it, st);
			if (it.failed) {
				fl.k = F_ERROR;
				break;
			}
			if (fl.k != F_NORMAL)
				break;
		}
		it.global = saved;
		return fl;
	}

	case Stmt::If: {
		Value c = eval(it, s->expr);
		if (it.failed) {
			ok.k = F_ERROR;
			return ok;
		}
		bool take = truthy(c);
		Scope *saved = it.global;
		it.global = scope_new(saved);
		Flow fl;
		const std::vector<Stmt *> &branch = take ? s->body : s->els;
		for (Stmt *st : branch) {
			fl = exec_stmt(it, st);
			if (it.failed) {
				fl.k = F_ERROR;
				break;
			}
			if (fl.k != F_NORMAL)
				break;
		}
		it.global = saved;
		return fl;
	}

	case Stmt::While: {
		for (;;) {
			Value c = eval(it, s->expr);
			if (it.failed) {
				ok.k = F_ERROR;
				return ok;
			}
			if (!truthy(c))
				break;
			Scope *saved = it.global;
			it.global = scope_new(saved);
			Flow fl;
			for (Stmt *st : s->body) {
				fl = exec_stmt(it, st);
				if (it.failed) {
					fl.k = F_ERROR;
					break;
				}
				if (fl.k != F_NORMAL)
					break;
			}
			it.global = saved;
			if (fl.k == F_BREAK)
				break;
			if (fl.k == F_CONTINUE)
				continue;
			if (fl.k == F_RETURN)
				return fl;
			if (fl.k == F_ERROR)
				return fl;
		}
		return ok;
	}

	case Stmt::Break:
		ok.k = F_BREAK;
		return ok;
	case Stmt::Continue:
		ok.k = F_CONTINUE;
		return ok;

	case Stmt::Return: {
		Value v = s->expr ? eval(it, s->expr) : v_nil();
		if (it.failed) {
			ok.k = F_ERROR;
			return ok;
		}
		ok.k = F_RETURN;
		ok.v = v;
		return ok;
	}
	}
	return ok;
}

/* ---------------------------------------------------------------
 * 顶层：安装内置函数，然后执行程序
 * --------------------------------------------------------------- */
void install_builtins(Interp &it)
{
	for (int i = 0; kBuiltins[i].name; i++) {
		FuncVal *fv = (FuncVal *)arena_alloc(sizeof(FuncVal));
		new (fv) FuncVal();
		fv->name = kBuiltins[i].name;
		fv->builtin = kBuiltins[i].id;
		scope_define(it.global, kBuiltins[i].name, v_func(fv));
	}
}

} // namespace

int run_program(Program *p) { return run_program_argv(p, 0, nullptr); }

int run_program_argv(Program *p, int argc, char **argv)
{
	Interp it;
	it.global = scope_new(nullptr);
	install_builtins(it);

	/* 脚本参数放进 $argv（args() 内置读取它） */
	Value av = v_list();
	for (int i = 0; i < argc; i++)
		av.list->items->push_back(v_str(argv[i]));
	scope_define(it.global, "$argv", av);

	for (Stmt *s : p->stmts) {
		exec_stmt(it, s);
		if (it.failed)
			break;
	}
	return it.failed ? it.status : 0;
}

/* ---------------------------------------------------------------
 * 可复用求值上下文（REPL）
 * --------------------------------------------------------------- */
struct EvalCtx {
	Interp it;
};

EvalCtx *eval_ctx_new()
{
	EvalCtx *c = (EvalCtx *)arena_alloc(sizeof(EvalCtx));
	new (&c->it) Interp();
	c->it.global = scope_new(nullptr);
	install_builtins(c->it);
	return c;
}

std::string eval_expr_ctx(EvalCtx *ctx, Program *p)
{
	Interp &it = ctx->it;
	it.failed = false;
	it.status = 0;
	std::string out = "nil";
	if (p->stmts.size() == 1 && p->stmts[0] &&
	    p->stmts[0]->kind == Stmt::ExprStmt) {
		Value v = eval(it, p->stmts[0]->expr);
		if (!it.failed)
			out = to_string(v);
		return out;
	}
	eval_in_ctx(ctx, p);
	return out;
}

int eval_in_ctx(EvalCtx *ctx, Program *p)
{
	Interp &it = ctx->it;
	it.failed = false;
	it.status = 0;
	for (Stmt *s : p->stmts) {
		exec_stmt(it, s);
		if (it.failed)
			break;
	}
	return it.failed ? it.status : 0;
}

} // namespace mo
