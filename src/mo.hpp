/*
 * mo.hpp -- 墨 (Mo) 语言：核心类型、词法、语法接口
 *
 * Mo 是一门小巧的动态类型脚本语言（long 整数 / UTF-8 字节串 / bool / nil /
 * 函数 / 列表），源文件扩展名 .mo。实现分为四块：
 *
 *   lexer.cpp  -- 手写扫描器，产出 Token 序列
 *   parser.cpp -- 递归下降 + Pratt 表达式解析，直接构建 AST
 *   vm.cpp     -- 树遍历求值器（作用域用指针，支持闭包与递归）
 *   main.cpp   -- 命令行驱动（run / repl / check / version）
 */
#ifndef MO_HPP
#define MO_HPP

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace mo {

inline constexpr const char *kVersion = "1.0.0";
inline constexpr const char *kName = "Mo";
inline constexpr const char *kExt = "mo";

/* ---------------------------------------------------------------
 * 位置
 * --------------------------------------------------------------- */
struct Loc {
	const char *file = "<input>";
	int line = 1;
	int col = 1;
};

/* ---------------------------------------------------------------
 * 词法单元
 * --------------------------------------------------------------- */
enum class Tok : uint8_t {
	End = 0,
	Int,
	Str,
	Ident,
	KwLet,
	KwFn,
	KwReturn,
	KwIf,
	KwElse,
	KwWhile,
	KwBreak,
	KwContinue,
	KwPrint,
	KwTrue,
	KwFalse,
	KwNil,
	OpPlus,
	OpMinus,
	OpStar,
	OpSlash,
	OpPercent,
	OpAssign,
	OpPlusEq,
	OpMinusEq,
	OpStarEq,
	OpSlashEq,
	OpPercentEq,
	OpEq,
	OpNe,
	OpLt,
	OpLe,
	OpGt,
	OpGe,
	OpAnd,
	OpOr,
	OpNot,
	LParen,
	RParen,
	LBrace,
	RBrace,
	LBracket,
	RBracket,
	Comma,
	Semi,
	Colon,
	Dot
};

const char *tok_name(Tok t);

struct Token {
	Tok kind = Tok::End;
	long ival = 0;
	std::string sval; // 标识符 / 字符串字面量
	Loc loc;
};

/* ---------------------------------------------------------------
 * AST
 * --------------------------------------------------------------- */
struct Expr;
struct Stmt;

struct Expr {
	enum Kind {
		Int,
		Str,
		True,
		False,
		Nil,
		Var,
		Unary,
		Binary,
		Assign,
		Call,
		Index,
		List,
		Field
	} kind = Int;

	Loc loc;
	long ival = 0;
	std::string sval;         // Str
	std::string name;        // Var / Call / Field / Assign（名字部分）
	Tok op = Tok::End;        // Unary / Binary / Assign
	Expr *a = nullptr;        // 左 / 操作数 / 调用者 / 被赋值目标
	Expr *b = nullptr;        // 右
	Expr *idx = nullptr;      // Index 的下标
	std::vector<Expr *> args; // Call 参数
};

struct Stmt {
	enum Kind {
		ExprStmt,
		Print,
		Let,
		Fn,
		Block,
		If,
		While,
		Break,
		Continue,
		Return
	} kind = ExprStmt;

	Loc loc;
	std::string name;           // Let / Fn
	Expr *expr = nullptr;       // ExprStmt / Print / Let 初值 / Return / If、While 条件
	std::vector<Expr *> params; // Fn 参数（只支持标识符）
	std::vector<Expr *> args;   // Print 的表达式列表（可多个）
	std::vector<Stmt *> body;   // Fn / Block / If-then / While
	std::vector<Stmt *> els;    // If-else
};

struct Program {
	std::vector<Stmt *> stmts;
};

/* ---------------------------------------------------------------
 * 词法 / 语法 / 诊断
 * --------------------------------------------------------------- */
[[noreturn]] void fatal(const char *fmt, ...);
void diag(const Loc &loc, const char *kind, const char *fmt, ...);
void diag_warn(const Loc &loc, const char *fmt, ...);
void diag_note(const Loc &loc, const char *fmt, ...);

void lex(const std::string &src, const char *file, std::vector<Token> &out);
Program *parse(const std::vector<Token> &toks, const char *file);

/* ---------------------------------------------------------------
 * 输入工具
 * --------------------------------------------------------------- */
std::string read_file(const char *path);
std::string read_stream(FILE *f);

/* ---------------------------------------------------------------
 * 求值
 * --------------------------------------------------------------- */
int run_program(Program *p);

/* 编译：Mo -> C（用于 `mo compile`，见 compile.hpp） */
std::string compile_to_c(Program *p, const char *src_name);
int run_program_argv(Program *p, int argc, char **argv);

/* 可复用的求值上下文（REPL 使用）：同一份全局作用域跨多次求值存活 */
struct EvalCtx;
EvalCtx *eval_ctx_new();
int eval_in_ctx(EvalCtx *ctx, Program *p);
/* 求值程序里唯一的表达式语句，返回其可打印字符串（REPL 回显用） */
std::string eval_expr_ctx(EvalCtx *ctx, Program *p);

int repl_run();

/* ---------------------------------------------------------------
 * 分配器（整个进程生命期）
 * --------------------------------------------------------------- */
void *alloc_raw(size_t n);
void *arena_alloc(size_t n);

inline char *arena_dup(const char *s)
{
	size_t n = 0;
	while (s[n])
		n++;
	char *p = (char *)arena_alloc(n + 1);
	for (size_t i = 0; i <= n; i++)
		p[i] = s[i];
	return p;
}

inline char *arena_dupn(const char *s, size_t n)
{
	char *p = (char *)arena_alloc(n + 1);
	for (size_t i = 0; i < n; i++)
		p[i] = s[i];
	p[n] = '\0';
	return p;
}

/* 小工具：把 long 写进缓冲区（不依赖 locale） */
inline void long_to_str(long v, char *buf, size_t cap)
{
	if (cap == 0)
		return;
	if (v == 0) {
		buf[0] = '0';
		if (cap > 1)
			buf[1] = '\0';
		return;
	}
	unsigned long u;
	bool neg = v < 0;
	if (neg)
		u = (unsigned long)(-(v + 1)) + 1UL;
	else
		u = (unsigned long)v;
	char tmp[32];
	int n = 0;
	while (u > 0 && n < (int)sizeof(tmp)) {
		tmp[n++] = (char)('0' + (int)(u % 10));
		u /= 10;
	}
	size_t k = 0;
	if (neg && k + 1 < cap)
		buf[k++] = '-';
	while (n > 0 && k + 1 < cap)
		buf[k++] = tmp[--n];
	buf[k] = '\0';
}

} // namespace mo

#endif /* MO_HPP */
