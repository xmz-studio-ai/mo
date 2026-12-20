/*
 * diag.cpp -- 诊断输出、token 名称表、致命错误、小分配器
 */
#include "mo.hpp"

#include <cstdarg>
#include <cstdlib>
#include <cstring>

namespace mo {

void *alloc_raw(size_t n)
{
	void *p = std::malloc(n ? n : 1);
	if (!p)
		fatal("out of memory");
	return p;
}

/* ---------------------------------------------------------------
 * token 名字
 * --------------------------------------------------------------- */
const char *tok_name(Tok t)
{
	switch (t) {
	case Tok::End: return "end of file";
	case Tok::Int: return "integer";
	case Tok::Str: return "string";
	case Tok::Ident: return "identifier";
	case Tok::KwLet: return "'let'";
	case Tok::KwFn: return "'fn'";
	case Tok::KwReturn: return "'return'";
	case Tok::KwIf: return "'if'";
	case Tok::KwElse: return "'else'";
	case Tok::KwWhile: return "'while'";
	case Tok::KwBreak: return "'break'";
	case Tok::KwContinue: return "'continue'";
	case Tok::KwPrint: return "'print'";
	case Tok::KwTrue: return "'true'";
	case Tok::KwFalse: return "'false'";
	case Tok::KwNil: return "'nil'";
	case Tok::OpPlus: return "'+'";
	case Tok::OpMinus: return "'-'";
	case Tok::OpStar: return "'*'";
	case Tok::OpSlash: return "'/'";
	case Tok::OpPercent: return "'%'";
	case Tok::OpAssign: return "'='";
	case Tok::OpPlusEq: return "'+='";
	case Tok::OpMinusEq: return "'-='";
	case Tok::OpStarEq: return "'*='";
	case Tok::OpSlashEq: return "'/='";
	case Tok::OpPercentEq: return "'%='";
	case Tok::OpEq: return "'=='";
	case Tok::OpNe: return "'!='";
	case Tok::OpLt: return "'<'";
	case Tok::OpLe: return "'<='";
	case Tok::OpGt: return "'>'";
	case Tok::OpGe: return "'>='";
	case Tok::OpAnd: return "'&&'";
	case Tok::OpOr: return "'||'";
	case Tok::OpNot: return "'!'";
	case Tok::LParen: return "'('";
	case Tok::RParen: return "')'";
	case Tok::LBrace: return "'{'";
	case Tok::RBrace: return "'}'";
	case Tok::LBracket: return "'['";
	case Tok::RBracket: return "']'";
	case Tok::Comma: return "','";
	case Tok::Semi: return "';'";
	case Tok::Colon: return "':'";
	case Tok::Dot: return "'.'";
	}
	return "token";
}

/* ---------------------------------------------------------------
 * 诊断
 * --------------------------------------------------------------- */
void diag(const Loc &loc, const char *kind, const char *fmt, ...)
{
	const char *file = loc.file ? loc.file : "<input>";
	if (loc.line > 0)
		std::fprintf(stderr, "%s:%d:%d: %s: ", file, loc.line, loc.col, kind);
	else
		std::fprintf(stderr, "%s: %s: ", file, kind);
	va_list ap;
	va_start(ap, fmt);
	std::vfprintf(stderr, fmt, ap);
	va_end(ap);
	std::fputc('\n', stderr);
}

void diag_warn(const Loc &loc, const char *fmt, ...)
{
	const char *file = loc.file ? loc.file : "<input>";
	std::fprintf(stderr, "%s:%d:%d: warning: ", file, loc.line, loc.col);
	va_list ap;
	va_start(ap, fmt);
	std::vfprintf(stderr, fmt, ap);
	va_end(ap);
	std::fputc('\n', stderr);
}

void diag_note(const Loc &loc, const char *fmt, ...)
{
	const char *file = loc.file ? loc.file : "<input>";
	std::fprintf(stderr, "%s:%d:%d: note: ", file, loc.line, loc.col);
	va_list ap;
	va_start(ap, fmt);
	std::vfprintf(stderr, fmt, ap);
	va_end(ap);
	std::fputc('\n', stderr);
}

void fatal(const char *fmt, ...)
{
	std::fprintf(stderr, "mo: ");
	va_list ap;
	va_start(ap, fmt);
	std::vfprintf(stderr, fmt, ap);
	va_end(ap);
	std::fputc('\n', stderr);
	std::exit(70);
}

/* ---------------------------------------------------------------
 * 大块分配器：所有 AST / 值对象直接从进程生命期的堆里取，
 * 避免每个节点单独 malloc / 泄漏跟踪。
 * --------------------------------------------------------------- */
namespace {
constexpr size_t kChunk = 64 * 1024;
struct Chunk {
	Chunk *next;
	size_t used;
	size_t cap;
	char data[1];
};
Chunk *g_head = nullptr;
} // namespace

void *arena_alloc(size_t n)
{
	n = (n + 15) & ~(size_t)15;
	if (!g_head || g_head->used + n > g_head->cap) {
		size_t cap = kChunk;
		if (cap < n + 64)
			cap = n + 64;
		Chunk *c = (Chunk *)alloc_raw(sizeof(Chunk) + cap);
		c->next = g_head;
		c->used = 0;
		c->cap = cap;
		g_head = c;
	}
	void *p = g_head->data + g_head->used;
	g_head->used += n;
	return p;
}

} // namespace mo
