/*
 * parser.cpp -- 墨 (Mo) 递归下降 / Pratt 解析器
 *
 * 语法（非正式）：
 *
 *   program   := stmt* EOF
 *   stmt      := let_decl | fn_decl | if_stmt | while_stmt | block
 *              | break | continue | return | print_stmt | expr_stmt
 *   let_decl  := 'let' IDENT ('=' expr)? ';'
 *   fn_decl   := 'fn' IDENT '(' params ')' block
 *   if_stmt   := 'if' '(' expr ')' block ('else' (if_stmt | block))?
 *   while_stmt:= 'while' '(' expr ')' block
 *   block     := '{' stmt* '}'
 *   return    := 'return' expr? ';'
 *   print     := 'print' expr ';'
 *   expr_stmt := expr ';'
 *
 *   表达式（Pratt）：
 *     assign  : prefix ('=' assign)?
 *     or      : and ('||' and)*
 *     and     : equality ('&&' equality)*
 *     compare : add (('=='|'!='|'<'|'<='|'>'|'>=') add)*
 *     add     : mul (('+'|'-') mul)*
 *     mul     : unary (('*'|'/'|'%') unary)*
 *     unary   : ('-'|'!' unary) | postfix
 *     postfix : primary ('(' args ')' | '[' expr ']')*
 *     primary : INT | STR | IDENT | 'true' | 'false' | 'nil'
 *             | '(' expr ')' | '[' args ']'
 */
#include "mo.hpp"

namespace mo {

namespace {

struct Parser {
	const std::vector<Token> &toks;
	size_t i = 0;
	const char *file;

	Parser(const std::vector<Token> &t, const char *f) : toks(t), file(f) {}

	const Token &cur() const { return toks[i]; }
	const Token &nth(size_t k) const
	{
		size_t j = i + k;
		if (j >= toks.size())
			j = toks.size() - 1;
		return toks[j];
	}
	bool at(Tok k) const { return cur().kind == k; }

	Loc loc() const
	{
		Loc l = cur().loc;
		l.file = file;
		return l;
	}

	[[noreturn]] void perr(const char *fmt) const
	{
		Loc l = loc();
		l.file = file;
		diag(l, "syntax error", "%s", fmt);
		std::exit(1);
	}

	const Token &eat(Tok k, const char *what)
	{
		if (!at(k)) {
			char buf[128];
			snprintf(buf, sizeof buf, "expected %s but found %s", what,
			         tok_name(cur().kind));
			perr(buf);
		}
		return toks[i++];
	}

	bool eat_if(Tok k)
	{
		if (at(k)) {
			i++;
			return true;
		}
		return false;
	}

	Expr *mk(Expr::Kind k, Loc l)
	{
		Expr *e = (Expr *)arena_alloc(sizeof(Expr));
		new (e) Expr();
		e->kind = k;
		e->loc = l;
		return e;
	}

	Stmt *mks(Stmt::Kind k, Loc l)
	{
		Stmt *s = (Stmt *)arena_alloc(sizeof(Stmt));
		new (s) Stmt();
		s->kind = k;
		s->loc = l;
		return s;
	}

	/* -----------------------------------------------------------
	 * 语句
	 * ----------------------------------------------------------- */
	std::vector<Stmt *> parse_program()
	{
		std::vector<Stmt *> out;
		while (!at(Tok::End)) {
			while (eat_if(Tok::Semi))
				;
			if (at(Tok::End))
				break;
			out.push_back(parse_stmt());
		}
		return out;
	}

	std::vector<Stmt *> parse_block()
	{
		eat(Tok::LBrace, "'{'");
		std::vector<Stmt *> out;
		while (!at(Tok::RBrace) && !at(Tok::End)) {
			while (eat_if(Tok::Semi))
				;
			if (at(Tok::RBrace))
				break;
			out.push_back(parse_stmt());
		}
		eat(Tok::RBrace, "'}'");
		return out;
	}

	Stmt *parse_stmt()
	{
		Loc l = loc();
		switch (cur().kind) {
		case Tok::KwLet: {
			i++;
			const Token &nm = eat(Tok::Ident, "variable name");
			Stmt *s = mks(Stmt::Let, l);
			s->name = nm.sval;
			if (eat_if(Tok::OpAssign))
				s->expr = parse_expr();
			eat(Tok::Semi, "';'");
			return s;
		}
		case Tok::KwFn: {
			i++;
			const Token &nm = eat(Tok::Ident, "function name");
			Stmt *s = mks(Stmt::Fn, l);
			s->name = nm.sval;
			eat(Tok::LParen, "'('");
			if (!at(Tok::RParen)) {
				for (;;) {
					const Token &p = eat(Tok::Ident, "parameter name");
					Expr *pe = mk(Expr::Var, p.loc);
					pe->name = p.sval;
					s->params.push_back(pe);
					if (!eat_if(Tok::Comma))
						break;
				}
			}
			eat(Tok::RParen, "')'");
			s->body = parse_block();
			return s;
		}
		case Tok::KwIf:
			return parse_if_stmt();
		case Tok::KwWhile: {
			i++;
			Stmt *s = mks(Stmt::While, l);
			eat(Tok::LParen, "'('");
			s->expr = parse_expr();
			eat(Tok::RParen, "')'");
			s->body = parse_block();
			return s;
		}
		case Tok::LBrace: {
			Stmt *s = mks(Stmt::Block, l);
			s->body = parse_block();
			return s;
		}
		case Tok::KwBreak:
			i++;
			eat(Tok::Semi, "';'");
			return mks(Stmt::Break, l);
		case Tok::KwContinue:
			i++;
			eat(Tok::Semi, "';'");
			return mks(Stmt::Continue, l);
		case Tok::KwReturn: {
			i++;
			Stmt *s = mks(Stmt::Return, l);
			if (!at(Tok::Semi) && !at(Tok::RBrace) && !at(Tok::End))
				s->expr = parse_expr();
			eat(Tok::Semi, "';'");
			return s;
		}
		case Tok::KwPrint: {
			i++;
			Stmt *s = mks(Stmt::Print, l);
			s->expr = parse_expr();
			while (eat_if(Tok::Comma))
				s->args.push_back(parse_expr());
			eat(Tok::Semi, "';'");
			return s;
		}
		default:
			break;
		}
		Stmt *s = mks(Stmt::ExprStmt, l);
		s->expr = parse_expr();
		eat(Tok::Semi, "';'");
		return s;
	}

	Stmt *parse_if_stmt()
	{
		Loc l = loc();
		eat(Tok::KwIf, "'if'");
		Stmt *s = mks(Stmt::If, l);
		eat(Tok::LParen, "'('");
		s->expr = parse_expr();
		eat(Tok::RParen, "')'");
		s->body = parse_block();
		if (eat_if(Tok::KwElse)) {
			if (at(Tok::KwIf)) {
				Stmt *nested = parse_if_stmt();
				s->els.push_back(nested);
			} else {
				s->els = parse_block();
			}
		}
		return s;
	}

	/* -----------------------------------------------------------
	 * 表达式
	 * ----------------------------------------------------------- */
	Expr *parse_expr() { return parse_assign(); }

	Expr *parse_assign()
	{
		Expr *lhs = parse_or();
		if (at(Tok::OpAssign) || at(Tok::OpPlusEq) || at(Tok::OpMinusEq) ||
		    at(Tok::OpStarEq) || at(Tok::OpSlashEq) || at(Tok::OpPercentEq)) {
			Tok op = cur().kind;
			Loc l = loc();
			i++;
			Expr *rhs = parse_assign();
			if (lhs->kind != Expr::Var && lhs->kind != Expr::Index &&
			    lhs->kind != Expr::Field) {
				perr("invalid assignment target");
			}
			Expr *e = mk(Expr::Assign, l);
			e->op = op;
			e->a = lhs;
			e->b = rhs;
			return e;
		}
		return lhs;
	}

	Expr *parse_or()
	{
		Expr *e = parse_and();
		while (at(Tok::OpOr)) {
			Loc l = loc();
			i++;
			Expr *r = parse_and();
			Expr *b = mk(Expr::Binary, l);
			b->op = Tok::OpOr;
			b->a = e;
			b->b = r;
			e = b;
		}
		return e;
	}

	Expr *parse_and()
	{
		Expr *e = parse_cmp();
		while (at(Tok::OpAnd)) {
			Loc l = loc();
			i++;
			Expr *r = parse_cmp();
			Expr *b = mk(Expr::Binary, l);
			b->op = Tok::OpAnd;
			b->a = e;
			b->b = r;
			e = b;
		}
		return e;
	}

	Expr *parse_cmp()
	{
		Expr *e = parse_add();
		for (;;) {
			Tok k = cur().kind;
			if (k != Tok::OpEq && k != Tok::OpNe && k != Tok::OpLt &&
			    k != Tok::OpLe && k != Tok::OpGt && k != Tok::OpGe)
				break;
			Loc l = loc();
			i++;
			Expr *r = parse_add();
			Expr *b = mk(Expr::Binary, l);
			b->op = k;
			b->a = e;
			b->b = r;
			e = b;
		}
		return e;
	}

	Expr *parse_add()
	{
		Expr *e = parse_mul();
		for (;;) {
			Tok k = cur().kind;
			if (k != Tok::OpPlus && k != Tok::OpMinus)
				break;
			Loc l = loc();
			i++;
			Expr *r = parse_mul();
			Expr *b = mk(Expr::Binary, l);
			b->op = k;
			b->a = e;
			b->b = r;
			e = b;
		}
		return e;
	}

	Expr *parse_mul()
	{
		Expr *e = parse_unary();
		for (;;) {
			Tok k = cur().kind;
			if (k != Tok::OpStar && k != Tok::OpSlash && k != Tok::OpPercent)
				break;
			Loc l = loc();
			i++;
			Expr *r = parse_unary();
			Expr *b = mk(Expr::Binary, l);
			b->op = k;
			b->a = e;
			b->b = r;
			e = b;
		}
		return e;
	}

	Expr *parse_unary()
	{
		if (at(Tok::OpMinus) || at(Tok::OpNot)) {
			Tok op = cur().kind;
			Loc l = loc();
			i++;
			Expr *inner = parse_unary();
			Expr *u = mk(Expr::Unary, l);
			u->op = op;
			u->a = inner;
			return u;
		}
		return parse_postfix();
	}

	Expr *parse_postfix()
	{
		Expr *e = parse_primary();
		for (;;) {
			if (at(Tok::LParen)) {
				Loc l = loc();
				i++;
				Expr *c = mk(Expr::Call, l);
				c->a = e;
				if (!at(Tok::RParen)) {
					for (;;) {
						c->args.push_back(parse_expr());
						if (!eat_if(Tok::Comma))
							break;
					}
				}
				eat(Tok::RParen, "')'");
				e = c;
				continue;
			}
			if (at(Tok::LBracket)) {
				Loc l = loc();
				i++;
				Expr *ix = mk(Expr::Index, l);
				ix->a = e;
				if (at(Tok::Colon)) {
					/* s[:j] 或 s[:] */
					i++;
					ix->idx = nullptr;
					if (!at(Tok::RBracket))
						ix->b = parse_expr();
					eat(Tok::RBracket, "']'");
					ix->op = Tok::Colon;
					e = ix;
					continue;
				}
				ix->idx = parse_expr();
				if (at(Tok::Colon)) {
					/* s[i:j] 或 s[i:] */
					i++;
					if (at(Tok::RBracket)) {
						ix->b = nullptr;
					} else {
						ix->b = parse_expr();
					}
					ix->op = Tok::Colon;
				}
				eat(Tok::RBracket, "']'");
				e = ix;
				continue;
			}
			if (at(Tok::Dot)) {
				Loc l = loc();
				i++;
				const Token &nm = eat(Tok::Ident, "field name");
				Expr *f = mk(Expr::Field, l);
				f->a = e;
				f->name = nm.sval;
				e = f;
				continue;
			}
			break;
		}
		return e;
	}

	Expr *parse_primary()
	{
		Loc l = loc();
		switch (cur().kind) {
		case Tok::Int: {
			long v = cur().ival;
			i++;
			Expr *e = mk(Expr::Int, l);
			e->ival = v;
			return e;
		}
		case Tok::Str: {
			std::string s = cur().sval;
			i++;
			Expr *e = mk(Expr::Str, l);
			e->sval = std::move(s);
			return e;
		}
		case Tok::KwTrue: i++; return mk(Expr::True, l);
		case Tok::KwFalse: i++; return mk(Expr::False, l);
		case Tok::KwNil: i++; return mk(Expr::Nil, l);
		case Tok::Ident: {
			std::string nm = cur().sval;
			i++;
			Expr *e = mk(Expr::Var, l);
			e->name = std::move(nm);
			return e;
		}
		case Tok::LParen: {
			i++;
			Expr *e = parse_expr();
			eat(Tok::RParen, "')'");
			return e;
		}
		case Tok::LBracket: {
			i++;
			Expr *e = mk(Expr::List, l);
			if (!at(Tok::RBracket)) {
				for (;;) {
					e->args.push_back(parse_expr());
					if (!eat_if(Tok::Comma))
						break;
				}
			}
			eat(Tok::RBracket, "']'");
			return e;
		}
		default:
			break;
		}
		{
			char buf[128];
			snprintf(buf, sizeof buf, "unexpected %s", tok_name(cur().kind));
			perr(buf);
		}
	}
};

} // namespace

Program *parse(const std::vector<Token> &toks, const char *file)
{
	Parser p(toks, file);
	Program *prog = (Program *)arena_alloc(sizeof(Program));
	new (prog) Program();
	prog->stmts = p.parse_program();
	return prog;
}

} // namespace mo
