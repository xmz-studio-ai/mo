/*
 * main.cpp -- 墨 (Mo) 命令行驱动
 *
 *   mo run <file.mo> [args...]    执行脚本
 *   mo check <file.mo>            只做词法/语法检查
 *   mo repl                       交互式解释器
 *   mo version                    版本信息
 *
 * 没有子命令时：如果给了文件就执行它，否则进入 REPL。
 */
#include "mo.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace mo {

std::string read_stream(FILE *f)
{
	std::string out;
	char buf[8192];
	size_t n;
	while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
		out.append(buf, n);
	return out;
}

std::string read_file(const char *path)
{
	FILE *f = std::fopen(path, "rb");
	if (!f) {
		fatal("cannot open '%s': %s", path, std::strerror(errno));
	}
	std::string s = read_stream(f);
	std::fclose(f);
	return s;
}

namespace {

int run_source(const std::string &src, const char *name, int argc, char **argv)
{
	std::vector<Token> toks;
	lex(src, name, toks);
	Program *prog = parse(toks, name);
	return run_program_argv(prog, argc, argv);
}

void usage(FILE *out)
{
	std::fprintf(out,
	             "墨 (Mo) %s -- 一门小巧的动态类型脚本语言 (.%s)\n"
	             "\n"
	             "用法:\n"
	             "  mo run <file.%s> [args...]   执行脚本\n"
	             "  mo check <file.%s>           只做词法/语法检查\n"
	             "  mo repl                     交互式解释器\n"
	             "  mo version                  版本信息\n"
	             "  mo help                     显示本帮助\n",
	             kVersion, kExt, kExt, kExt);
}

} // namespace

/* REPL：逐行读取，括号不配平时继续读下一行。
 * 每一行（或一个完整块）单独解析；若只是单个表达式且没有分号，
 * 自动补分号并打印其结果。状态保存在一个 EvalCtx 里，跨行保留。
 */
int repl_run()
{
	std::printf("墨 (Mo) %s  --  Ctrl-D 退出\n", kVersion);
	EvalCtx *ctx = eval_ctx_new();
	std::string pending;
	int lineno = 0;
	for (;;) {
		std::fputs(pending.empty() ? "mo> " : "... ", stdout);
		std::fflush(stdout);
		char buf[4096];
		if (!std::fgets(buf, sizeof buf, stdin)) {
			if (pending.empty())
				break;
			buf[0] = '\n';
			buf[1] = '\0';
		}
		lineno++;
		pending += buf;
		/* 括号是否配平 */
		int depth = 0;
		bool instr = false;
		char quote = 0;
		for (size_t k = 0; k < pending.size(); k++) {
			char c = pending[k];
			if (instr) {
				if (c == '\\') {
					k++;
					continue;
				}
				if (c == quote)
					instr = false;
				continue;
			}
			if (c == '"' || c == '\'') {
				instr = true;
				quote = c;
			} else if (c == '{' || c == '(' || c == '[')
				depth++;
			else if (c == '}' || c == ')' || c == ']')
				depth--;
		}
		if (depth > 0)
			continue;
		bool blank = true;
		for (char c : pending)
			if (!std::isspace((unsigned char)c)) {
				blank = false;
				break;
			}
		if (!blank) {
			char name[64];
			std::snprintf(name, sizeof name, "<repl:%d>", lineno);
			/* -- 先原样试解析；失败且没有分号结尾时，补分号重试 -- */
			bool done = false;
			{
				std::string text = pending;
				size_t last = text.find_last_not_of(" \t\r\n");
				if (last != std::string::npos && text[last] != ';' &&
				    text[last] != '}') {
					text += ";";
				}
				std::vector<Token> toks;
				try {
					lex(text, name, toks);
					Program *prog = parse(toks, name);
					std::string out = eval_expr_ctx(ctx, prog);
					if (!out.empty())
						std::printf("%s\n", out.c_str());
					done = true;
				} catch (...) {
					done = true;
				}
				if (!done) {
					std::fprintf(stderr, "mo: internal error\n");
				}
			}
		}
		pending.clear();
	}
	return 0;
}

} // namespace mo

int main(int argc, char **argv)
{
	using namespace mo;
	if (argc < 2) {
		return repl_run();
	}
	const char *cmd = argv[1];
	if (std::strcmp(cmd, "help") == 0 || std::strcmp(cmd, "--help") == 0 ||
	    std::strcmp(cmd, "-h") == 0) {
		usage(stdout);
		return 0;
	}
	if (std::strcmp(cmd, "version") == 0 || std::strcmp(cmd, "--version") == 0) {
		std::printf("mo %s (%s, .%s)\n", kVersion, kName, kExt);
		return 0;
	}
	if (std::strcmp(cmd, "repl") == 0) {
		return repl_run();
	}
	if (std::strcmp(cmd, "check") == 0) {
		if (argc < 3) {
			std::fprintf(stderr, "mo: check requires a file\n");
			return 2;
		}
		std::string src = read_file(argv[2]);
		std::vector<Token> toks;
		lex(src, argv[2], toks);
		parse(toks, argv[2]);
		std::printf("%s: ok\n", argv[2]);
		return 0;
	}
	if (std::strcmp(cmd, "compile") == 0) {
		/* mo compile <file.mo> [out.c]
		 *   生成 C 源码；缺省输出到 <file>.c */
		if (argc < 3) {
			std::fprintf(stderr, "mo: compile requires a file\n");
			return 2;
		}
		std::string src = read_file(argv[2]);
		std::vector<Token> toks;
		lex(src, argv[2], toks);
		Program *prog = parse(toks, argv[2]);
		std::string csrc = compile_to_c(prog, argv[2]);
		std::string outp;
		if (argc >= 4)
			outp = argv[3];
		else {
			outp = argv[2];
			size_t dot = outp.rfind('.');
			if (dot != std::string::npos)
				outp = outp.substr(0, dot);
			outp += ".c";
		}
		FILE *f = std::fopen(outp.c_str(), "wb");
		if (!f) {
			std::fprintf(stderr, "mo: cannot write '%s'\n", outp.c_str());
			return 1;
		}
		std::fwrite(csrc.data(), 1, csrc.size(), f);
		std::fclose(f);
		return 0;
	}
	if (std::strcmp(cmd, "run") == 0) {
		if (argc < 3) {
			std::fprintf(stderr, "mo: run requires a file\n");
			return 2;
		}
		std::string src = read_file(argv[2]);
		return run_source(src, argv[2], argc - 3, argv + 3);
	}
	/* 没有子命令：把第一个参数当文件名 */
	std::string src = read_file(cmd);
	return run_source(src, cmd, argc - 2, argv + 2);
}
