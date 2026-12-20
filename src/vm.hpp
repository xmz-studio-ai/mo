/*
 * vm.hpp -- 墨 (Mo) 运行时值表示与求值器内部接口
 */
#ifndef MO_VM_HPP
#define MO_VM_HPP

#include "mo.hpp"

#include <string>
#include <vector>

namespace mo {

/* ---------------------------------------------------------------
 * 运行时值
 * --------------------------------------------------------------- */
enum class VK : uint8_t { Nil, Int, Bool, Str, Func, List };

struct Value;
struct Scope;

struct FuncVal {
	Stmt *fn = nullptr;      // AST 节点（Fn）或 null 表示内置
	int builtin = 0;         // 内置函数编号（0 = 非内置）
	std::string name;
	std::vector<std::string> params;
	std::vector<Stmt *> body;
	Scope *captured = nullptr; // 闭包捕获的环境（定义时的 scope）
};

struct ListVal {
	std::vector<Value> *items = nullptr;
};

struct Value {
	VK kind = VK::Nil;
	long i = 0;
	bool b = false;
	std::string *s = nullptr;   // arena，UTF-8 字节串
	FuncVal *fn = nullptr;
	ListVal *list = nullptr;
};

/* 内置函数编号 */
enum {
	BI_NONE = 0,
	BI_LEN,
	BI_STR,
	BI_INT,
	BI_PRINT,
	BI_TYPE,
	BI_PUSH,
	BI_POP,
	BI_RANGE,
	BI_EXIT,
	BI_ARGS,
	BI_ASSERT,
	BI_CLOCK,
	BI_SUBSTR,
	BI_ORD,
	BI_CHR,
	BI_SPLIT,
	BI_JOIN,
	BI_ABS,
	BI_MAX,
	BI_MIN
};

/* ---------------------------------------------------------------
 * 作用域与解释器
 * --------------------------------------------------------------- */
struct Binding {
	std::string name;
	Value v;
};

struct Scope {
	Scope *parent = nullptr;
	std::vector<Binding> *vars = nullptr;
};

struct Interp {
	Scope *global = nullptr;
	int depth = 0;
	bool failed = false;
	int status = 0;
	std::vector<std::string> call_stack; // 用于回溯
};

} // namespace mo

#endif /* MO_VM_HPP */
