/*
 * compile.cpp -- 墨 (Mo) → C 编译器
 *
 * 生成的 C 代码依赖 rt/mo_rt.h 的运行时。
 * 目标：可读、可对比（自举时用 Mo 写的同款编译器生成同输出的 C 文本）。
 */
#include "compile.hpp"

#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace mo {

namespace {

struct Comp {
	Program *prog = nullptr;
	std::string file;
	std::ostringstream out;
	std::set<std::string> globals; // 顶层 let 的名字
	std::map<std::string, int> fn_arity; // 顶层 fn 的参数个数
	int tmp = 0;

	std::string tmpname()
	{
		char buf[32];
		snprintf(buf, sizeof buf, "_t%d", tmp++);
		return buf;
	}

	/* 表达式 -> C 表达式（MoVal*） */
	std::string expr(Expr *e)
	{
		if (!e)
			return "mo_nil()";
		switch (e->kind) {
		case Expr::Int: {
			char buf[48];
			snprintf(buf, sizeof buf, "mo_int(%ldL)", e->ival);
			return buf;
		}
		case Expr::Str: {
			/* 用转义后的 C 字符串字面量 */
			std::string s = "\"";
			for (char c : e->sval) {
				if (c == '\\' || c == '"')
					s += '\\';
				if (c == '\n')
					s += "\\n";
				else if (c == '\t')
					s += "\\t";
				else if (c == '\r')
					s += "\\r";
				else if ((unsigned char)c < 32) {
					char buf[8];
					snprintf(buf, sizeof buf, "\\%03o", (unsigned char)c);
					s += buf;
				} else
					s += c;
			}
			s += "\"";
			char buf[64];
			snprintf(buf, sizeof buf, "mo_str(%s, %ldL)", s.c_str(),
			         (long)e->sval.size());
			return buf;
		}
		case Expr::True: return "mo_bool(1)";
		case Expr::False: return "mo_bool(0)";
		case Expr::Nil: return "mo_nil()";
		case Expr::Var: {
			static const char *bis[] = {"len","str","int","type","ord","chr",
			                            "abs","pop","clock","args", nullptr};
			for (int i = 0; bis[i]; i++)
				if (e->name == bis[i])
					return "mo_builtin_val(\"" + e->name + "\")";
			return "g_" + e->name;
		}
		case Expr::Unary: {
			if (e->op == Tok::OpMinus)
				return "mo_int(-" + expr(e->a) + "->i)";
			return "mo_bool(!" + expr(e->a) + "->i && !mo_truthy(" +
			       expr(e->a) + "))";
		}
		case Expr::Binary: return bin(e);
		case Expr::Call: return call(e);
		case Expr::List: {
			/* 用 mo_list_of(n, ...) 一次性构造，避免乱序求值 */
			std::string s = "mo_list_of(" + std::to_string(e->args.size());
			for (Expr *a : e->args)
				s += ", " + expr(a);
			s += ")";
			return s;
		}
		case Expr::Index: {
			std::string b = expr(e->a);
			if (e->op == Tok::Colon) {
				std::string lo = e->idx ? "(" + expr(e->idx) + ")->i" : "0L";
				std::string hi = e->b ? "(" + expr(e->b) + ")->i"
				                      : "(-1L)";
				/* mo_slice(base, lo, hi) 里 hi<0 表示“到末尾” */
				if (!e->b)
					return "mo_slice_to_end(" + b + ", " + lo + ")";
				return "mo_slice(" + b + ", " + lo + ", " + hi + ")";
			}
			return "mo_index(" + b + ", (" + expr(e->idx) + ")->i)";
		}
		case Expr::Assign: return assign(e);
		case Expr::Field: return "mo_nil()";
		}
		return "mo_nil()";
	}

	/* 赋值表达式（语句位置用）；返回被赋的值 */
	std::string assign(Expr *e)
	{
		Expr *t = e->a;
		if (t->kind == Expr::Var) {
			std::string name = t->name;
			std::string rhs = expr(e->b);
			std::string lhs;
			if (globals.count(name))
				lhs = "g_" + name;
			else
				lhs = "g_" + name; /* 未声明则当全局 */
			if (e->op == Tok::OpAssign)
				return "(" + lhs + " = " + rhs + ")";
			std::string op;
			switch (e->op) {
			case Tok::OpPlusEq: op = "+"; break;
			case Tok::OpMinusEq: op = "-"; break;
			case Tok::OpStarEq: op = "*"; break;
			case Tok::OpSlashEq: op = "/"; break;
			case Tok::OpPercentEq: op = "%"; break;
			default: op = "+"; break;
			}
			if (op == "+" )
				return "(" + lhs + " = mo_add(" + lhs + ", " + rhs + "))";
			return "(" + lhs + " = mo_int(" + lhs + "->i " + op + " " +
			       rhs + "->i))";
		}
		return "mo_nil()";
	}

	std::string bin(Expr *e)
	{
		std::string a = expr(e->a), b = expr(e->b);
		switch (e->op) {
		case Tok::OpPlus: return "mo_add(" + a + ", " + b + ")";
		case Tok::OpMinus: return "mo_int(" + a + "->i - " + b + "->i)";
		case Tok::OpStar: return "mo_int(" + a + "->i * " + b + "->i)";
		case Tok::OpSlash: return "mo_int(" + a + "->i / " + b + "->i)";
		case Tok::OpPercent: return "mo_int(" + a + "->i % " + b + "->i)";
		case Tok::OpEq: return "mo_bool(mo_equal(" + a + ", " + b + "))";
		case Tok::OpNe: return "mo_bool(!mo_equal(" + a + ", " + b + "))";
		case Tok::OpLt:
			return "mo_bool(mo_cmp(" + a + ", " + b + ") < 0)";
		case Tok::OpLe:
			return "mo_bool(mo_cmp(" + a + ", " + b + ") <= 0)";
		case Tok::OpGt:
			return "mo_bool(mo_cmp(" + a + ", " + b + ") > 0)";
		case Tok::OpGe:
			return "mo_bool(mo_cmp(" + a + ", " + b + ") >= 0)";
		case Tok::OpAnd:
			return "mo_bool(mo_truthy(" + a + ") && mo_truthy(" + b + "))";
		case Tok::OpOr:
			return "mo_bool(mo_truthy(" + a + ") || mo_truthy(" + b + "))";
		}
		return "mo_nil()";
	}

	std::string call(Expr *e)
	{
		Expr *ce = e->a;
		std::string args;
		for (size_t i = 0; i < e->args.size(); i++) {
			if (i)
				args += ", ";
			args += expr(e->args[i]);
		}
		if (ce->kind == Expr::Var) {
			const std::string &nm = ce->name;
			if (nm == "len") return "mo_bi_len(" + args + ")";
			if (nm == "str") return "mo_bi_str(" + args + ")";
			if (nm == "int") return "mo_bi_int(" + args + ")";
			if (nm == "type") return "mo_bi_type(" + args + ")";
			if (nm == "ord") return "mo_bi_ord(" + args + ")";
			if (nm == "chr") return "mo_bi_chr((" + args + ")->i)";
			if (nm == "abs") return "mo_bi_abs(" + args + ")";
			if (nm == "substr") {
				if (e->args.size() == 2)
					return "mo_substr2(" + args + ")";
				return "mo_substr3(" + args + ")";
			}
			if (nm == "split") return "mo_bi_split(" + args + ")";
			if (nm == "join") return "mo_bi_join(" + args + ")";
			if (nm == "read_file") return "mo_bi_read_file(" + args + ")";
			if (nm == "write_file") return "mo_bi_write_file(" + args + ")";
			if (nm == "env") return "mo_bi_env(" + args + ")";
			if (nm == "range")
				return "mo_bi_range2((MoVal*[]){" + args + "}, " +
				       std::to_string(e->args.size()) + ")";
			if (nm == "print") return "mo_bi_print(" + args + ")";
			if (nm == "push")
				return "mo_list_push(" + args + ")";
			if (nm == "pop") return "mo_list_pop(" + args + ")";
			if (nm == "exit") return "mo_bi_exit(" + args + ")";
			if (nm == "clock") return "mo_bi_clock()";
			if (nm == "max")
				return "mo_bi_max((MoVal*[]){" + args + "}, " +
				       std::to_string(e->args.size()) + ")";
			if (nm == "min")
				return "mo_bi_min((MoVal*[]){" + args + "}, " +
				       std::to_string(e->args.size()) + ")";
			return "(mo_call(g_" + nm + ", (MoVal*[]){" + args + "}, " +
			       std::to_string(e->args.size()) + "))";
		}
		return "mo_nil()";
	}

	void stmt(Stmt *s, int indent, bool in_fn)
	{
		std::string pad(indent, ' ');
		switch (s->kind) {
		case Stmt::ExprStmt:
			out << pad << "(void)(" << expr(s->expr) << ");\n";
			break;
		case Stmt::Print:
			out << pad << "mo_bi_print((MoVal*[]){";
			out << expr(s->expr);
			for (Expr *a : s->args)
				out << ", " << expr(a);
			out << "}, " << (1 + s->args.size()) << ");\n";
			break;
		case Stmt::Let:
			out << pad << "g_" << s->name << " = "
			    << (s->expr ? expr(s->expr) : "mo_nil()") << ";\n";
			break;
		case Stmt::Fn:
			break; /* 顶层 fn 单独生成 */
		case Stmt::Block:
			for (Stmt *x : s->body)
				stmt(x, indent, in_fn);
			break;
		case Stmt::If:
			out << pad << "if (mo_truthy(" << expr(s->expr) << ")) {\n";
			for (Stmt *x : s->body)
				stmt(x, indent + 2, in_fn);
			out << pad << "}";
			if (!s->els.empty()) {
				out << " else {\n";
				for (Stmt *x : s->els)
					stmt(x, indent + 2, in_fn);
				out << pad << "}";
			}
			out << "\n";
			break;
		case Stmt::While:
			out << pad << "while (mo_truthy(" << expr(s->expr) << ")) {\n";
			for (Stmt *x : s->body)
				stmt(x, indent + 2, in_fn);
			out << pad << "}\n";
			break;
		case Stmt::Break:
			out << pad << "break;\n";
			break;
		case Stmt::Continue:
			out << pad << "continue;\n";
			break;
		case Stmt::Return:
			if (in_fn)
				out << pad << "return "
				    << (s->expr ? expr(s->expr) : "mo_nil()") << ";\n";
			else
				out << pad << "return "
				    << (s->expr ? expr(s->expr) : "mo_nil()") << ";\n";
			break;
		}
	}

	void scan_expr(Expr *e)
	{
		if (!e)
			return;
		if (e->kind == Expr::Var)
			globals.insert(e->name);
		if (e->kind == Expr::Assign && e->a && e->a->kind == Expr::Var)
			globals.insert(e->a->name);
		scan_expr(e->a);
		scan_expr(e->b);
		scan_expr(e->idx);
		for (Expr *x : e->args)
			scan_expr(x);
	}
	void scan_stmt(Stmt *s)
	{
		if (!s)
			return;
		if (s->kind == Stmt::Let)
			globals.insert(s->name);
		if (s->kind == Stmt::Fn) {
			globals.insert(s->name);
			for (Expr *p : s->params)
				globals.insert(p->name);
		}
		scan_expr(s->expr);
		for (Expr *x : s->params)
			scan_expr(x);
		for (Expr *x : s->args)
			scan_expr(x);
		for (Stmt *x : s->body)
			scan_stmt(x);
		for (Stmt *x : s->els)
			scan_stmt(x);
	}
	void collect()
	{
		for (Stmt *s : prog->stmts) {
			if (s->kind == Stmt::Fn)
				fn_arity[s->name] = (int)s->params.size();
			if (s->kind == Stmt::Fn) {
				/* 函数体里的局部变量也走全局槽（简单起见） */
			}
			scan_stmt(s);
		}
	}

	void emit_fn(Stmt *f)
	{
		out << "static MoVal *fn_" << f->name << "(MoVal **a)\n{\n";
		for (size_t i = 0; i < f->params.size(); i++) {
			out << "  g_" << f->params[i]->name << " = a[" << i << "];\n";
		}
		for (Stmt *s : f->body)
			stmt(s, 2, true);
		out << "  return mo_nil();\n}\n\n";
	}

	std::string build()
	{
		collect();
		out << "/* generated by mo compile (Mo -> C) */\n";
		out << "#include \"mo_rt.h\"\n\n";
		out << "/* 全局槽（Mo 没有块级作用域的时候，变量都住这里） */\n";
		for (const std::string &g : globals)
			out << "static MoVal *g_" << g << ";\n";
		/* 函数值全局 */
		for (auto &kv : fn_arity) {
			/* 函数名同时可作为值：g_<name> 也装函数值 */
		}
		out << "\n";

		out << "static MoVal *mo_add(MoVal *a, MoVal *b)\n{\n";
		out << "  if (a->tag == 3 && b->tag == 3) return mo_str_concat(a, b);\n";
		out << "  if (a->tag == 4 && b->tag == 4) return mo_list_concat(a, b);\n";
		out << "  return mo_int(a->i + b->i);\n}\n\n";
		out << "static int mo_cmp(MoVal *a, MoVal *b)\n{\n";
		out << "  if (a->tag == 3 && b->tag == 3) {\n";
		out << "    MoInt n = a->s->len < b->s->len ? a->s->len : b->s->len;\n";
		out << "    int c = memcmp(a->s->s, b->s->s, (size_t)n);\n";
		out << "    if (c) return c;\n";
		out << "    return a->s->len < b->s->len ? -1 : (a->s->len > b->s->len ? 1 : 0);\n";
		out << "  }\n";
		out << "  return a->i < b->i ? -1 : (a->i > b->i ? 1 : 0);\n}\n\n";
		out << "static MoVal *mo_bi_range2(MoVal **a, long n)\n{\n";
		out << "  if (n == 1) return mo_bi_range(0, a[0]->i, 1);\n";
		out << "  if (n == 2) return mo_bi_range(a[0]->i, a[1]->i, 1);\n";
		out << "  return mo_bi_range(a[0]->i, a[1]->i, a[2]->i);\n}\n";
		out << "static MoVal *mo_bi_max(MoVal **a, long n)\n{\n";
		out << "  MoVal *m = a[0]; for (long i=1;i<n;i++) if (a[i]->i > m->i) m=a[i];\n";
		out << "  return m;\n}\n";
		out << "static MoVal *mo_bi_min(MoVal **a, long n)\n{\n";
		out << "  MoVal *m = a[0]; for (long i=1;i<n;i++) if (a[i]->i < m->i) m=a[i];\n";
		out << "  return m;\n}\n\n";

		/* 先声明所有函数原型 */
		for (Stmt *s : prog->stmts)
			if (s->kind == Stmt::Fn)
				out << "static MoVal *fn_" << s->name << "(MoVal **a);\n";
		out << "\n";
		for (Stmt *s : prog->stmts)
			if (s->kind == Stmt::Fn)
				emit_fn(s);

		out << "int main(int argc, char **argv)\n{\n";
		out << "  mo_args_set(argc > 1 ? argc - 1 : 0, argv + 1);\n";
		for (Stmt *s : prog->stmts) {
			if (s->kind == Stmt::Fn) {
				/* 让 fn 名字可作为值（g_<name> = mo_fn(...)） */
				out << "  g_" << s->name << " = mo_fn(fn_" << s->name
				    << ", \"" << s->name << "\");\n";
			}
		}
		for (Stmt *s : prog->stmts) {
			if (s->kind == Stmt::Fn)
				continue;
			stmt(s, 2, false);
		}
		out << "  return 0;\n}\n";
		return out.str();
	}
};

} // namespace

std::string compile_to_c(Program *p, const char *src_name)
{
	Comp c;
	c.prog = p;
	c.file = src_name ? src_name : "<input>";
	(void)c.file;
	return c.build();
}

} // namespace mo
