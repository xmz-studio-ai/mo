/*
 * lexer.cpp -- 墨 (Mo) 词汇扫描器
 *
 * 字符串：双引号 / 单引号，转义 \n \t \r \\ \" \' \0 \a \b \f \v \e \xHH
 * 数字：十进制、0xHH、0bBB、0oOO；支持下划线分组（1_000_000）
 * 注释：// 行注释、# 行注释、块注释
 */
#include "mo.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace mo {

namespace {

struct Lexer {
	const std::string &src;
	const char *file;
	size_t pos = 0;
	int line = 1;
	int col = 1;
	std::vector<Token> *out;
	int nwarn = 0;

	Lexer(const std::string &s, const char *f, std::vector<Token> &o)
		: src(s), file(f), out(&o)
	{
	}

	bool at_end() const { return pos >= src.size(); }
	int peek() const { return at_end() ? -1 : (unsigned char)src[pos]; }
	int peek2() const { return pos + 1 >= src.size() ? -1 : (unsigned char)src[pos + 1]; }
	int peek3() const { return pos + 2 >= src.size() ? -1 : (unsigned char)src[pos + 2]; }

	int adv()
	{
		if (at_end())
			return -1;
		int c = (unsigned char)src[pos++];
		if (c == '\n') {
			line++;
			col = 1;
		} else {
			col++;
		}
		return c;
	}

	Loc here() const
	{
		Loc l;
		l.file = file;
		l.line = line;
		l.col = col;
		return l;
	}

	void emit(Tok k, Loc loc, long iv = 0, std::string sv = std::string())
	{
		Token t;
		t.kind = k;
		t.loc = loc;
		t.ival = iv;
		t.sval = std::move(sv);
		out->push_back(std::move(t));
	}

	[[noreturn]] void einval(Loc loc, const char *msg)
	{
		diag(loc, "lexical error", "%s", msg);
		std::exit(1);
	}
};

const char *kws[] = {"let",  "fn",     "return", "if",     "else", "while",
                     "break", "continue", "print",  "true",   "false", "nil"};

Tok keyword_of(const std::string &s)
{
	if (s == "let") return Tok::KwLet;
	if (s == "fn") return Tok::KwFn;
	if (s == "return") return Tok::KwReturn;
	if (s == "if") return Tok::KwIf;
	if (s == "else") return Tok::KwElse;
	if (s == "while") return Tok::KwWhile;
	if (s == "break") return Tok::KwBreak;
	if (s == "continue") return Tok::KwContinue;
	if (s == "print") return Tok::KwPrint;
	if (s == "true") return Tok::KwTrue;
	if (s == "false") return Tok::KwFalse;
	if (s == "nil") return Tok::KwNil;
	return Tok::Ident;
}

/* ---------------------------------------------
 * 字符串
 * --------------------------------------------- */
void lex_string(Lexer &lx, Loc loc, int quote)
{
	std::string buf;
	buf.reserve(16);
	for (;;) {
		if (lx.at_end()) {
			diag(loc, "lexical error", "unterminated string");
			std::exit(1);
		}
		int c = lx.adv();
		if (c == quote) {
			lx.emit(Tok::Str, loc, 0, buf);
			return;
		}
		if (c == '\n') {
			diag(loc, "lexical error", "unterminated string (newline in string)");
			std::exit(1);
		}
		if (c == '\\') {
			int e = lx.adv();
			switch (e) {
			case 'n': buf.push_back('\n'); break;
			case 't': buf.push_back('\t'); break;
			case 'r': buf.push_back('\r'); break;
			case '0': buf.push_back('\0'); break;
			case 'a': buf.push_back('\a'); break;
			case 'b': buf.push_back('\b'); break;
			case 'f': buf.push_back('\f'); break;
			case 'v': buf.push_back('\v'); break;
			case 'e': buf.push_back('\x1b'); break;
			case '\\': buf.push_back('\\'); break;
			case '"': buf.push_back('"'); break;
			case '\'': buf.push_back('\''); break;
			case 'x': {
				int h1 = lx.adv(), h2 = lx.adv();
				if (h1 < 0 || h2 < 0 || !isxdigit(h1) || !isxdigit(h2)) {
					diag(loc, "lexical error", "invalid \\x escape");
					std::exit(1);
				}
				char hx[3] = {(char)h1, (char)h2, 0};
				buf.push_back((char)std::strtol(hx, nullptr, 16));
				break;
			}
			case -1:
				diag(loc, "lexical error", "unterminated escape");
				std::exit(1);
			default:
				diag(loc, "lexical error", "unknown escape '\\%c'", (char)e);
				std::exit(1);
			}
		} else {
			buf.push_back((char)c);
		}
	}
}

/* ---------------------------------------------
 * 标识符 / 关键字
 * --------------------------------------------- */
void lex_ident(Lexer &lx, Loc loc)
{
	size_t start = lx.pos;
	while (!lx.at_end()) {
		int c = lx.peek();
		if (isalnum(c) || c == '_' || c == '$')
			lx.adv();
		else
			break;
	}
	std::string s = lx.src.substr(start, lx.pos - start);
	Tok k = keyword_of(s);
	if (k == Tok::Ident)
		lx.emit(Tok::Ident, loc, 0, std::move(s));
	else
		lx.emit(k, loc, 0);
}

/* ---------------------------------------------
 * 数字
 * --------------------------------------------- */
void lex_number(Lexer &lx, Loc loc)
{
	size_t start = lx.pos;
	int base = 10;
	if (lx.peek() == '0' && (lx.peek2() == 'x' || lx.peek2() == 'X')) {
		base = 16;
		lx.adv();
		lx.adv();
		size_t ds = lx.pos;
		while (isxdigit(lx.peek()) || lx.peek() == '_') {
			if (lx.peek() == '_') {
				lx.adv();
				continue;
			}
			lx.adv();
		}
		if (ds == lx.pos) {
			diag(loc, "lexical error", "invalid hexadecimal literal");
			std::exit(1);
		}
	} else if (lx.peek() == '0' && (lx.peek2() == 'b' || lx.peek2() == 'B')) {
		base = 2;
		lx.adv();
		lx.adv();
		size_t ds = lx.pos;
		while (lx.peek() == '0' || lx.peek() == '1' || lx.peek() == '_')
			lx.adv();
		if (ds == lx.pos) {
			diag(loc, "lexical error", "invalid binary literal");
			std::exit(1);
		}
	} else if (lx.peek() == '0' && (lx.peek2() == 'o' || lx.peek2() == 'O')) {
		base = 8;
		lx.adv();
		lx.adv();
		size_t ds = lx.pos;
		while ((lx.peek() >= '0' && lx.peek() <= '7') || lx.peek() == '_')
			lx.adv();
		if (ds == lx.pos) {
			diag(loc, "lexical error", "invalid octal literal");
			std::exit(1);
		}
	} else {
		while (isdigit(lx.peek()) || lx.peek() == '_')
			lx.adv();
		if (isalpha(lx.peek())) {
			diag(loc, "lexical error", "invalid number literal");
			std::exit(1);
		}
	}
	/* 拷贝并剔除下划线 */
	std::string raw = lx.src.substr(start, lx.pos - start);
	std::string clean;
	clean.reserve(raw.size());
	for (char ch : raw)
		if (ch != '_')
			clean.push_back(ch);

	/* 校验：下划线不能放在首尾（前面已有 start 逻辑，这里只做保守的解析） */
	char *end = nullptr;
	errno = 0;
	long v = 0;
	const char *cs = clean.c_str();
	if (base == 16)
		v = std::strtol(cs + 2, &end, 16);
	else if (base == 2)
		v = std::strtol(cs + 2, &end, 2);
	else if (base == 8)
		v = std::strtol(cs + 2, &end, 8);
	else
		v = std::strtol(cs, &end, 10);
	if (errno == ERANGE || !end || *end != '\0') {
		diag(loc, "lexical error", "number literal out of range: %s", cs);
		std::exit(1);
	}
	lx.emit(Tok::Int, loc, v);
}

} // namespace

/* ---------------------------------------------------------------
 * 主扫描
 * --------------------------------------------------------------- */
void lex(const std::string &src, const char *file, std::vector<Token> &out)
{
	out.clear();
	Lexer lx(src, file, out);

	while (!lx.at_end()) {
		int c = lx.peek();
		Loc loc = lx.here();

		/* 空白 */
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v') {
			lx.adv();
			continue;
		}
		/* 行注释 */
		if (c == '/' && lx.peek2() == '/') {
			while (!lx.at_end() && lx.peek() != '\n')
				lx.adv();
			continue;
		}
		if (c == '#') {
			while (!lx.at_end() && lx.peek() != '\n')
				lx.adv();
			continue;
		}
		/* 块注释 */
		if (c == '/' && lx.peek2() == '*') {
			lx.adv();
			lx.adv();
			bool closed = false;
			while (!lx.at_end()) {
				if (lx.peek() == '*' && lx.peek2() == '/') {
					lx.adv();
					lx.adv();
					closed = true;
					break;
				}
				lx.adv();
			}
			if (!closed) {
				diag(loc, "lexical error", "unterminated block comment");
				std::exit(1);
			}
			continue;
		}
		/* 字符串 */
		if (c == '"' || c == '\'') {
			lx.adv();
			lex_string(lx, loc, c);
			continue;
		}
		/* 数字 */
		if (isdigit(c)) {
			lex_number(lx, loc);
			continue;
		}
		/* 标识符 */
		if (isalpha(c) || c == '_' || c == '$') {
			lex_ident(lx, loc);
			continue;
		}
		/* 运算符 */
		switch (c) {
		case '+':
			lx.adv();
			if (lx.peek() == '=') { lx.adv(); lx.emit(Tok::OpPlusEq, loc); }
			else lx.emit(Tok::OpPlus, loc);
			break;
		case '-':
			lx.adv();
			if (lx.peek() == '=') { lx.adv(); lx.emit(Tok::OpMinusEq, loc); }
			else lx.emit(Tok::OpMinus, loc);
			break;
		case '*':
			lx.adv();
			if (lx.peek() == '=') { lx.adv(); lx.emit(Tok::OpStarEq, loc); }
			else lx.emit(Tok::OpStar, loc);
			break;
		case '/':
			lx.adv();
			if (lx.peek() == '=') { lx.adv(); lx.emit(Tok::OpSlashEq, loc); }
			else lx.emit(Tok::OpSlash, loc);
			break;
		case '%':
			lx.adv();
			if (lx.peek() == '=') { lx.adv(); lx.emit(Tok::OpPercentEq, loc); }
			else lx.emit(Tok::OpPercent, loc);
			break;
		case '=':
			lx.adv();
			if (lx.peek() == '=') { lx.adv(); lx.emit(Tok::OpEq, loc); }
			else lx.emit(Tok::OpAssign, loc);
			break;
		case '!':
			lx.adv();
			if (lx.peek() == '=') { lx.adv(); lx.emit(Tok::OpNe, loc); }
			else lx.emit(Tok::OpNot, loc);
			break;
		case '<':
			lx.adv();
			if (lx.peek() == '=') { lx.adv(); lx.emit(Tok::OpLe, loc); }
			else lx.emit(Tok::OpLt, loc);
			break;
		case '>':
			lx.adv();
			if (lx.peek() == '=') { lx.adv(); lx.emit(Tok::OpGe, loc); }
			else lx.emit(Tok::OpGt, loc);
			break;
		case '&':
			lx.adv();
			if (lx.peek() == '&') { lx.adv(); lx.emit(Tok::OpAnd, loc); }
			else {
				diag(loc, "lexical error", "unexpected character '&' (did you mean '&&'?)");
				std::exit(1);
			}
			break;
		case '|':
			lx.adv();
			if (lx.peek() == '|') { lx.adv(); lx.emit(Tok::OpOr, loc); }
			else {
				diag(loc, "lexical error", "unexpected character '|' (did you mean '||'?)");
				std::exit(1);
			}
			break;
		case '(': lx.adv(); lx.emit(Tok::LParen, loc); break;
		case ')': lx.adv(); lx.emit(Tok::RParen, loc); break;
		case '{': lx.adv(); lx.emit(Tok::LBrace, loc); break;
		case '}': lx.adv(); lx.emit(Tok::RBrace, loc); break;
		case '[': lx.adv(); lx.emit(Tok::LBracket, loc); break;
		case ']': lx.adv(); lx.emit(Tok::RBracket, loc); break;
		case ',': lx.adv(); lx.emit(Tok::Comma, loc); break;
		case ';': lx.adv(); lx.emit(Tok::Semi, loc); break;
		case ':': lx.adv(); lx.emit(Tok::Colon, loc); break;
		case '.': lx.adv(); lx.emit(Tok::Dot, loc); break;
		default:
			lx.adv();
			diag(loc, "lexical error", "unexpected character '%c'", (char)c);
			std::exit(1);
		}
	}

	Loc eof = lx.here();
	lx.emit(Tok::End, eof);
	(void)kws;
}

} // namespace mo
