# mo.mo -- 墨 (Mo) 自举解释器：用 Mo 写的 Mo 解释器
#
# 目标：用 Mo 语言本身实现词法/语法/求值，能够运行 Mo 程序。
# 这证明 Mo 具备自描述能力（自举）。
#
# 设计（为了语言能力所限，尽量简单直接）：
#   - token 表示为 [kind, ival, sval] 三元列表，kind 用字符串
#   - AST 用列表表示（tag 在首位）
#   - 环境是若干 scope 的链：每个 scope 是 [name, value] 对的列表

# ---------------------------------------------------------------
# 词法
# ---------------------------------------------------------------

fn is_digit(c) {
    return c >= "0" && c <= "9";
}
fn is_alpha(c) {
    return (c >= "a" && c <= "z") || (c >= "A" && c <= "Z") || c == "_" || c == "$";
}
fn is_alnum(c) {
    return is_alpha(c) || is_digit(c);
}
fn is_space(c) {
    return c == " " || c == "\t" || c == "\r" || c == "\n";
}

let KEYWORDS = ["let", "fn", "return", "if", "else", "while",
                "break", "continue", "print", "true", "false", "nil"];

fn is_keyword(s) {
    let i = 0;
    while (i < len(KEYWORDS)) {
        if (KEYWORDS[i] == s) { return 1; }
        i += 1;
    }
    return 0;
}

# 源码 -> token 列表
# token: [kind, num, text]
fn lex(src) {
    let toks = [];
    let n = len(src);
    let i = 0;
    while (i < n) {
        let c = src[i];
        if (is_space(c)) {
            i += 1;
            continue;
        }
        # 行注释
        if (c == "#" || (c == "/" && i + 1 < n && src[i+1] == "/")) {
            while (i < n && src[i] != "\n") { i += 1; }
            continue;
        }
        # 块注释
        if (c == "/" && i + 1 < n && src[i+1] == "*") {
            i += 2;
            while (i + 1 < n && !(src[i] == "*" && src[i+1] == "/")) { i += 1; }
            i += 2;
            continue;
        }
        # 字符串
        if (c == "\"" || c == "'") {
            let q = c;
            i += 1;
            let s = "";
            while (i < n && src[i] != q) {
                if (src[i] == "\\") {
                    i += 1;
                    let e = src[i];
                    if (e == "n") { s += "\n"; }
                    else if (e == "t") { s += "\t"; }
                    else if (e == "r") { s += "\r"; }
                    else if (e == "0") { s += "\0"; }
                    else { s += e; }
                } else {
                    s += src[i];
                }
                i += 1;
            }
            i += 1;
            push(toks, ["str", 0, s]);
            continue;
        }
        # 数字
        if (is_digit(c)) {
            let start = i;
            if (c == "0" && i + 1 < n && (src[i+1] == "x" || src[i+1] == "X")) {
                i += 2;
                while (i < n && is_hex(src[i])) { i += 1; }
                push(toks, ["int", hex_val(src[start:i]), ""]);
                continue;
            }
            while (i < n && is_digit(src[i])) { i += 1; }
            push(toks, ["int", int(src[start:i]), ""]);
            continue;
        }
        # 标识符 / 关键字
        if (is_alpha(c)) {
            let start = i;
            while (i < n && is_alnum(src[i])) { i += 1; }
            let w = src[start:i];
            if (is_keyword(w)) {
                push(toks, ["kw", 0, w]);
            } else {
                push(toks, ["ident", 0, w]);
            }
            continue;
        }
        # 两字符运算符
        let two = "";
        if (i + 1 < n) { two = src[i:i+2]; }
        if (two == "==") { push(toks, ["op", 0, "=="]); i += 2; continue; }
        if (two == "!=") { push(toks, ["op", 0, "!="]); i += 2; continue; }
        if (two == "<=") { push(toks, ["op", 0, "<="]); i += 2; continue; }
        if (two == ">=") { push(toks, ["op", 0, ">="]); i += 2; continue; }
        if (two == "&&") { push(toks, ["op", 0, "&&"]); i += 2; continue; }
        if (two == "||") { push(toks, ["op", 0, "||"]); i += 2; continue; }
        if (two == "+=") { push(toks, ["op", 0, "+="]); i += 2; continue; }
        if (two == "-=") { push(toks, ["op", 0, "-="]); i += 2; continue; }
        if (two == "*=") { push(toks, ["op", 0, "*="]); i += 2; continue; }
        if (two == "/=") { push(toks, ["op", 0, "/="]); i += 2; continue; }
        if (two == "%=") { push(toks, ["op", 0, "%="]); i += 2; continue; }
        # 单字符
        push(toks, ["op", 0, c]);
        i += 1;
    }
    push(toks, ["eof", 0, ""]);
    return toks;
}

fn is_hex(c) {
    return is_digit(c) || (c >= "a" && c <= "f") || (c >= "A" && c <= "F");
}
fn hex_val(s) {
    let v = 0;
    let i = 2;
    while (i < len(s)) {
        let c = s[i];
        let d = 0;
        if (is_digit(c)) { d = ord(c) - ord("0"); }
        else if (c >= "a" && c <= "f") { d = ord(c) - ord("a") + 10; }
        else { d = ord(c) - ord("A") + 10; }
        v = v * 16 + d;
        i += 1;
    }
    return v;
}

# ---------------------------------------------------------------
# 解析器：token 列表 -> AST
#
# AST 用列表表示：
#   表达式：
#     ["int", n]          ["str", s]         ["var", name]
#     ["bool", 0|1]       ["nil"]
#     ["un", op, e]       ["bin", op, a, b]
#     ["assign", name, op, e]
#     ["call", name, [args...]]
#     ["index", base, idx]        ["slice", base, lo|nil, hi|nil]
#     ["list", [items...]]
#   语句：
#     ["let", name, e|nil]         ["print", [exprs...]]
#     ["fn", name, [params...], [body...]]
#     ["block", [stmts...]]
#     ["if", cond, [then...], [else...]]
#     ["while", cond, [body...]]
#     ["break"]  ["continue"]     ["return", e|nil]
#     ["exprstmt", e]
# ---------------------------------------------------------------

# 极简内部错误（用 exit 让调用者知道）
fn perr(msg) {
    print "mo.mo: parse error:", msg;
    exit(1);
}

# Parser 状态：用列表 [tokens, pos]，因为 Mo 没有结构体/可变对象引用稳定，
# 这里用一个全局列表 pstate，解析函数读写它。
let PSTATE = [0, 0];  # [pos]

fn p_pos() { return PSTATE[0]; }
fn p_set(n) { PSTATE[0] = n; }
fn p_cur() { return cur_toks[PSTATE[0]]; }
fn p_kind() { let t = p_cur(); return t[0]; }
fn p_text() { let t = p_cur(); return t[2]; }
fn p_num()  { let t = p_cur(); return t[1]; }
fn p_adv()  { PSTATE[0] = PSTATE[0] + 1; }

fn p_at(kind, text) {
    let t = p_cur();
    if (t[0] != kind) { return 0; }
    if (text != "") { return t[2] == text; }
    return 1;
}
fn p_at_op(op) { return p_at("op", op); }
fn p_at_kw(kw) { return p_at("kw", kw); }

fn p_expect(kind, text, what) {
    if (!p_at(kind, text)) {
        let t = p_cur();
        perr("expected " + what + " but found " + t[0] + " '" + t[2] + "'");
    }
    let t = p_cur();
    p_adv();
    return t;
}

let cur_toks = [];

# 入口：把 token 列表装进 cur_toks，解析整个程序
fn parse_all(toks) {
    cur_toks = toks;
    PSTATE[0] = 0;
    let stmts = [];
    while (!p_at("eof", "")) {
        if (p_at_op(";")) { p_adv(); continue; }
        push(stmts, parse_stmt());
    }
    return stmts;
}

fn parse_block() {
    p_expect("op", "{", "'{'");
    let out = [];
    while (!p_at_op("}") && !p_at("eof", "")) {
        if (p_at_op(";")) { p_adv(); continue; }
        push(out, parse_stmt());
    }
    p_expect("op", "}", "'}'");
    return out;
}

fn parse_stmt() {
    if (p_at_kw("let")) {
        p_adv();
        let name = p_expect("ident", "", "variable name")[2];
        if (p_at_op("=")) {
            p_adv();
            let e = parse_expr();
            p_expect("op", ";", "';'");
            return ["let", name, e];
        }
        p_expect("op", ";", "';'");
        return ["let", name, nil];
    }
    if (p_at_kw("fn")) {
        p_adv();
        let name = p_expect("ident", "", "function name")[2];
        p_expect("op", "(", "'('");
        let params = [];
        if (!p_at_op(")")) {
            loop_eat_params(params);
        }
        p_expect("op", ")", "')'");
        let body = parse_block();
        return ["fn", name, params, body];
    }
    if (p_at_kw("if")) { return parse_if(); }
    if (p_at_kw("while")) {
        p_adv();
        p_expect("op", "(", "'('");
        let cond = parse_expr();
        p_expect("op", ")", "')'");
        let body = parse_block();
        return ["while", cond, body];
    }
    if (p_at_op("{")) {
        let body = parse_block();
        return ["block", body];
    }
    if (p_at_kw("break")) { p_adv(); p_expect("op", ";", "';'"); return ["break"]; }
    if (p_at_kw("continue")) { p_adv(); p_expect("op", ";", "';'"); return ["continue"]; }
    if (p_at_kw("return")) {
        p_adv();
        if (!p_at_op(";") && !p_at_op("}") && !p_at("eof", "")) {
            let e = parse_expr();
            p_expect("op", ";", "';'");
            return ["return", e];
        }
        p_expect("op", ";", "';'");
        return ["return", nil];
    }
    if (p_at_kw("print")) {
        p_adv();
        let xs = [];
        push(xs, parse_expr());
        while (p_at_op(",")) { p_adv(); push(xs, parse_expr()); }
        p_expect("op", ";", "';'");
        return ["print", xs];
    }
    let e = parse_expr();
    p_expect("op", ";", "';'");
    return ["exprstmt", e];
}

fn loop_eat_params(params) {
    push(params, p_expect("ident", "", "parameter name")[2]);
    while (p_at_op(",")) { p_adv(); push(params, p_expect("ident", "", "parameter name")[2]); }
}

fn parse_if() {
    p_adv();
    p_expect("op", "(", "'('");
    let cond = parse_expr();
    p_expect("op", ")", "')'");
    let body = parse_block();
    let els = [];
    if (p_at_kw("else")) {
        p_adv();
        if (p_at_kw("if")) {
            push(els, parse_if());
        } else {
            els = parse_block();
        }
    }
    return ["if", cond, body, els];
}

# ---------------------------------------------------------------
# 表达式解析（Pratt）
# ---------------------------------------------------------------
fn parse_expr() { return parse_assign(); }

fn parse_assign() {
    let lhs = parse_or();
    if (p_at_op("=") || p_at_op("+=") || p_at_op("-=") || p_at_op("*=") ||
        p_at_op("/=") || p_at_op("%=")) {
        let op = p_text();
        p_adv();
        let rhs = parse_assign();
        if (lhs[0] != "var" && lhs[0] != "index") {
            perr("invalid assignment target");
        }
        if (lhs[0] == "var") {
            return ["assign", lhs[1], op, rhs];
        }
        return ["index_assign", lhs[1], lhs[2], op, rhs];
    }
    return lhs;
}

fn parse_or() {
    let e = parse_and();
    while (p_at_op("||")) {
        p_adv();
        let r = parse_and();
        e = ["bin", "||", e, r];
    }
    return e;
}

fn parse_and() {
    let e = parse_cmp();
    while (p_at_op("&&")) {
        p_adv();
        let r = parse_cmp();
        e = ["bin", "&&", e, r];
    }
    return e;
}

fn parse_cmp() {
    let e = parse_add();
    while (p_at_op("==") || p_at_op("!=") || p_at_op("<") || p_at_op("<=") ||
           p_at_op(">") || p_at_op(">=")) {
        let op = p_text();
        p_adv();
        let r = parse_add();
        e = ["bin", op, e, r];
    }
    return e;
}

fn parse_add() {
    let e = parse_mul();
    while (p_at_op("+") || p_at_op("-")) {
        let op = p_text();
        p_adv();
        let r = parse_mul();
        e = ["bin", op, e, r];
    }
    return e;
}

fn parse_mul() {
    let e = parse_unary();
    while (p_at_op("*") || p_at_op("/") || p_at_op("%")) {
        let op = p_text();
        p_adv();
        let r = parse_unary();
        e = ["bin", op, e, r];
    }
    return e;
}

fn parse_unary() {
    if (p_at_op("-") || p_at_op("!")) {
        let op = p_text();
        p_adv();
        let inner = parse_unary();
        return ["un", op, inner];
    }
    return parse_postfix();
}

fn parse_postfix() {
    let e = parse_primary();
    while (1) {
        if (p_at_op("(")) {
            p_adv();
            let args = [];
            if (!p_at_op(")")) {
                push(args, parse_expr());
                while (p_at_op(",")) { p_adv(); push(args, parse_expr()); }
            }
            p_expect("op", ")", "')'");
            if (e[0] == "var") {
                e = ["call", e[1], args];
            } else {
                e = ["call_expr", e, args];
            }
            continue;
        }
        if (p_at_op("[")) {
            p_adv();
            # 切片？
            if (p_at_op(":")) {
                p_adv();
                let hi = nil;
                if (!p_at_op("]")) { hi = parse_expr(); }
                p_expect("op", "]", "']'");
                e = ["slice", e, nil, hi];
                continue;
            }
            let lo = parse_expr();
            if (p_at_op(":")) {
                p_adv();
                let hi = nil;
                if (!p_at_op("]")) { hi = parse_expr(); }
                p_expect("op", "]", "']'");
                e = ["slice", e, lo, hi];
                continue;
            }
            p_expect("op", "]", "']'");
            e = ["index", e, lo];
            continue;
        }
        break;
    }
    return e;
}

fn parse_primary() {
    let k = p_kind();
    if (k == "int") { let n = p_num(); p_adv(); return ["int", n]; }
    if (k == "str") { let s = p_text(); p_adv(); return ["str", s]; }
    if (k == "ident") { let nm = p_text(); p_adv(); return ["var", nm]; }
    if (p_at_kw("true")) { p_adv(); return ["bool", 1]; }
    if (p_at_kw("false")) { p_adv(); return ["bool", 0]; }
    if (p_at_kw("nil")) { p_adv(); return ["nil"]; }
    if (p_at_op("(")) {
        p_adv();
        let e = parse_expr();
        p_expect("op", ")", "')'");
        return e;
    }
    if (p_at_op("[")) {
        p_adv();
        let items = [];
        if (!p_at_op("]")) {
            push(items, parse_expr());
            while (p_at_op(",")) { p_adv(); push(items, parse_expr()); }
        }
        p_expect("op", "]", "']'");
        return ["list", items];
    }
    let t = p_cur();
    perr("unexpected token: " + k + " '" + t[2] + "'");
    return ["nil"];
}

# ---------------------------------------------------------------
# C 代码生成
#
# 约定（与 rt/mo_rt.h 一致）：
#   MoVal*  值          MoInt  整数
#   mo_int/mo_str/mo_bool/mo_nil/mo_list_of/mo_fn...
#   顶层 fn  ->  static MoVal *fn_NAME(MoVal **a) { ... }
#   let      ->  g_NAME 全局槽
#   函数体里的形参也用全局槽（简单起见：Mo 函数不是闭包，形参不重名）
# ---------------------------------------------------------------

let OUT = [];        # 输出行（字符串列表），最后 join
let GLB = [];        # 全局槽名
let FNS = [];        # 顶层函数名
let TMPN = 0;        # 临时名字计数
let LOCALS = [];     # 当前函数内的局部名字（C 局部变量）

fn o(s) { push(OUT, s); }

fn new_tmp() {
    TMPN = TMPN + 1;
    return "_t" + str(TMPN);
}

fn in_locals(name) {
    let i = 0;
    while (i < len(LOCALS)) {
        if (LOCALS[i] == name) { return 1; }
        i += 1;
    }
    return 0;
}

fn add_local(name) {
    if (!in_locals(name)) { push(LOCALS, name); }
}

fn add_glb(name) {
    if (name == "$argv") { return; }
    let i = 0;
    while (i < len(GLB)) {
        if (GLB[i] == name) { return; }
        i += 1;
    }
    push(GLB, name);
}

# 扫描 AST 收集需要全局槽的名字
fn scan_expr(e) {
    if (e == nil) { return; }
    let tag = e[0];
    if (tag == "var") { add_glb(e[1]); }
    if (tag == "assign") {
        add_glb(e[1]);
        scan_expr(e[3]);
    }
    if (tag == "bin") { scan_expr(e[2]); scan_expr(e[3]); }
    if (tag == "un") { scan_expr(e[2]); }
    if (tag == "index") { scan_expr(e[1]); scan_expr(e[2]); }
    if (tag == "slice") { scan_expr(e[1]); if (e[2] != nil) { scan_expr(e[2]); } if (e[3] != nil) { scan_expr(e[3]); } }
    if (tag == "list") {
        let i = 0;
        while (i < len(e[1])) { scan_expr(e[1][i]); i += 1; }
    }
    if (tag == "call") {
        let i = 0;
        while (i < len(e[2])) { scan_expr(e[2][i]); i += 1; }
    }
    if (tag == "call_expr") { scan_expr(e[1]); }
    if (tag == "index_assign") { scan_expr(e[1]); scan_expr(e[2]); scan_expr(e[4]); }
}

fn scan_stmt(s) {
    let tag = s[0];
    if (tag == "let") { add_glb(s[1]); if (s[2] != nil) { scan_expr(s[2]); } }
    if (tag == "fn") {
        add_glb(s[1]);
        let i = 0;
        while (i < len(s[2])) { add_glb(s[2][i]); i += 1; }
        let k = 0;
        while (k < len(s[3])) { scan_stmt(s[3][k]); k += 1; }
    }
    if (tag == "print") {
        let i = 0;
        while (i < len(s[1])) { scan_expr(s[1][i]); i += 1; }
    }
    if (tag == "exprstmt") { scan_expr(s[1]); }
    if (tag == "block") {
        let i = 0;
        while (i < len(s[1])) { scan_stmt(s[1][i]); i += 1; }
    }
    if (tag == "if") {
        scan_expr(s[1]);
        let i = 0;
        while (i < len(s[2])) { scan_stmt(s[2][i]); i += 1; }
        i = 0;
        while (i < len(s[3])) { scan_stmt(s[3][i]); i += 1; }
    }
    if (tag == "while") {
        scan_expr(s[1]);
        let i = 0;
        while (i < len(s[2])) { scan_stmt(s[2][i]); i += 1; }
    }
    if (tag == "return") { if (s[1] != nil) { scan_expr(s[1]); } }
    if (tag == "index_assign") { scan_expr(s[1]); scan_expr(s[2]); scan_expr(s[4]); }
}

# 把一个 Mo 字符串字面量转成 C 字符串字面量
fn c_quote(s) {
    let out = "\"";
    let i = 0;
    while (i < len(s)) {
        let c = s[i];
        if (c == "\\") { out += "\\\\"; }
        else if (c == "\"") { out += "\\\""; }
        else if (c == "\n") { out += "\\n"; }
        else if (c == "\t") { out += "\\t"; }
        else if (c == "\r") { out += "\\r"; }
        else if (ord(c) < 32) {
            # 3 位八进制
            let o1 = "0";
            let o2 = "0";
            let o3 = "0";
            out += "\\" + o1 + o2 + o3;
        }
        else { out += c; }
        i += 1;
    }
    out += "\"";
    return out;
}

# 表达式 -> C 表达式字符串
fn gen_expr(e) {
    let tag = e[0];
    if (tag == "int") { return "mo_int(" + str(e[1]) + "L)"; }
    if (tag == "str") { return "mo_str(" + c_quote(e[1]) + ", " + str(len(e[1])) + "L)"; }
    if (tag == "bool") { if (e[1] == 1) { return "mo_bool(1)"; } return "mo_bool(0)"; }
    if (tag == "nil") { return "mo_nil()"; }
    if (tag == "var") {
        if (e[1] == "$argv") { return "mo_bi_args()"; }
        if (in_locals(e[1])) { return "L_" + e[1]; }
        return "g_" + e[1];
    }
    if (tag == "un") {
        if (e[1] == "-") { return "mo_int(-((" + gen_expr(e[2]) + ")->i))"; }
        return "mo_bool(!mo_truthy(" + gen_expr(e[2]) + "))";
    }
    if (tag == "bin") { return gen_bin(e); }
    if (tag == "assign") {
        let lhs = "g_" + e[1];
        if (in_locals(e[1])) { lhs = "L_" + e[1]; }
        let rhs = gen_expr(e[3]);
        let op = e[2];
        if (op == "=") { return "(" + lhs + " = " + rhs + ")"; }
        if (op == "+=") { return "(" + lhs + " = mo_add(" + lhs + ", " + rhs + "))"; }
        if (op == "-=") { return "(" + lhs + " = mo_int((" + lhs + ")->i - (" + rhs + ")->i))"; }
        if (op == "*=") { return "(" + lhs + " = mo_int((" + lhs + ")->i * (" + rhs + ")->i))"; }
        if (op == "/=") { return "(" + lhs + " = mo_int((" + lhs + ")->i / (" + rhs + ")->i))"; }
        if (op == "%=") { return "(" + lhs + " = mo_int((" + lhs + ")->i % (" + rhs + ")->i))"; }
        return "mo_nil()";
    }
    if (tag == "index") {
        return "mo_index(" + gen_expr(e[1]) + ", (" + gen_expr(e[2]) + ")->i)";
    }
    if (tag == "slice") {
        let base = gen_expr(e[1]);
        if (e[3] == nil) {
            let lo = "0L";
            if (e[2] != nil) { lo = "(" + gen_expr(e[2]) + ")->i"; }
            return "mo_slice_to_end(" + base + ", " + lo + ")";
        }
        let lo = "0L";
        if (e[2] != nil) { lo = "(" + gen_expr(e[2]) + ")->i"; }
        let hi = "(" + gen_expr(e[3]) + ")->i";
        return "mo_slice(" + base + ", " + lo + ", " + hi + ")";
    }
    if (tag == "list") {
        let out = "mo_list_of(" + str(len(e[1]));
        let i = 0;
        while (i < len(e[1])) { out += ", " + gen_expr(e[1][i]); i += 1; }
        out += ")";
        return out;
    }
    if (tag == "call") { return gen_call(e); }
    if (tag == "call_expr") { return "mo_nil()"; }
    if (tag == "index_assign") {
        return "mo_set_index(" + gen_expr(e[1]) + ", (" + gen_expr(e[2]) +
               ")->i, " + gen_expr(e[4]) + ")";
    }
    return "mo_nil()";
}

fn gen_bin(e) {
    let op = e[1];
    let a = gen_expr(e[2]);
    let b = gen_expr(e[3]);
    if (op == "+") { return "mo_add(" + a + ", " + b + ")"; }
    if (op == "-") { return "mo_int((" + a + ")->i - (" + b + ")->i)"; }
    if (op == "*") { return "mo_int((" + a + ")->i * (" + b + ")->i)"; }
    if (op == "/") { return "mo_int((" + a + ")->i / (" + b + ")->i)"; }
    if (op == "%") { return "mo_int((" + a + ")->i % (" + b + ")->i)"; }
    if (op == "==") { return "mo_bool(mo_equal(" + a + ", " + b + "))"; }
    if (op == "!=") { return "mo_bool(!mo_equal(" + a + ", " + b + "))"; }
    if (op == "<") { return "mo_bool(mo_cmp(" + a + ", " + b + ") < 0)"; }
    if (op == "<=") { return "mo_bool(mo_cmp(" + a + ", " + b + ") <= 0)"; }
    if (op == ">") { return "mo_bool(mo_cmp(" + a + ", " + b + ") > 0)"; }
    if (op == ">=") { return "mo_bool(mo_cmp(" + a + ", " + b + ") >= 0)"; }
    if (op == "&&") { return "mo_bool(mo_truthy(" + a + ") && mo_truthy(" + b + "))"; }
    if (op == "||") { return "mo_bool(mo_truthy(" + a + ") || mo_truthy(" + b + "))"; }
    return "mo_nil()";
}

# 调用：内置名派发，否则直接 fn_NAME(...)
fn gen_call(e) {
    let name = e[1];
    let xs = e[2];
    let n = len(xs);
    let args = "";
    let i = 0;
    while (i < n) {
        if (i > 0) { args += ", "; }
        args += gen_expr(xs[i]);
        i += 1;
    }
    if (name == "len") { return "mo_bi_len(" + args + ")"; }
    if (name == "str") { return "mo_bi_str(" + args + ")"; }
    if (name == "int") { return "mo_bi_int(" + args + ")"; }
    if (name == "type") { return "mo_bi_type(" + args + ")"; }
    if (name == "ord") { return "mo_bi_ord(" + args + ")"; }
    if (name == "chr") { return "mo_bi_chr((" + args + ")->i)"; }
    if (name == "abs") { return "mo_bi_abs(" + args + ")"; }
    if (name == "substr") {
        if (n == 2) { return "mo_substr2(" + args + ")"; }
        return "mo_substr3(" + args + ")";
    }
    if (name == "split") { return "mo_bi_split(" + args + ")"; }
    if (name == "join") { return "mo_bi_join(" + args + ")"; }
    if (name == "read_file") { return "mo_bi_read_file(" + args + ")"; }
    if (name == "write_file") { return "mo_bi_write_file(" + args + ")"; }
    if (name == "env") { return "mo_bi_env(" + args + ")"; }
    if (name == "range") {
        return "mo_bi_range_n((MoVal*[]){" + args + "}, " + str(n) + ")";
    }
    if (name == "print") {
        return "mo_bi_print((MoVal*[]){" + args + "}, " + str(n) + ")";
    }
    if (name == "push") { return "mo_list_push(" + args + "), mo_nil()"; }
    if (name == "pop") { return "mo_list_pop(" + args + ")"; }
    if (name == "exit") { return "mo_bi_exit(" + args + ")"; }
    if (name == "clock") { return "mo_bi_clock()"; }
    if (name == "max") { return "mo_bi_max_n((MoVal*[]){" + args + "}, " + str(n) + ")"; }
    if (name == "min") { return "mo_bi_min_n((MoVal*)[]{" + args + "}, " + str(n) + ")"; }
    # 用户定义函数：直接调用
    return "fn_" + name + "((MoVal*[]){" + args + "})";
}

# 语句（缩进由调用方通过 pre 前缀控制）
fn gen_stmt(s, pre) {
    let tag = s[0];
    if (tag == "exprstmt") {
        if (s[1][0] == "index_assign") {
            gen_stmt(s[1], pre);
            return;
        }
        o(pre + "(void)(" + gen_expr(s[1]) + ");");
        return;
    }
    if (tag == "print") {
        let xs = s[1];
        let args = "";
        let i = 0;
        while (i < len(xs)) {
            if (i > 0) { args += ", "; }
            args += gen_expr(xs[i]);
            i += 1;
        }
        o(pre + "mo_bi_print((MoVal*[]){" + args + "}, " + str(len(xs)) + ");");
        return;
    }
    if (tag == "let") {
        let v = "mo_nil()";
        if (s[2] != nil) { v = gen_expr(s[2]); }
        if (in_locals(s[1])) {
            o(pre + "MoVal *L_" + s[1] + " = " + v + ";");
        } else {
            o(pre + "g_" + s[1] + " = " + v + ";");
        }
        return;
    }
    if (tag == "block") {
        let i = 0;
        while (i < len(s[1])) { gen_stmt(s[1][i], pre); i += 1; }
        return;
    }
    if (tag == "if") {
        o(pre + "if (mo_truthy(" + gen_expr(s[1]) + ")) {");
        let i = 0;
        while (i < len(s[2])) { gen_stmt(s[2][i], pre + "  "); i += 1; }
        if (len(s[3]) > 0) {
            o(pre + "} else {");
            i = 0;
            while (i < len(s[3])) { gen_stmt(s[3][i], pre + "  "); i += 1; }
            o(pre + "}");
            return;
        }
        o(pre + "}");
        return;
    }
    if (tag == "while") {
        o(pre + "while (mo_truthy(" + gen_expr(s[1]) + ")) {");
        let i = 0;
        while (i < len(s[2])) { gen_stmt(s[2][i], pre + "  "); i += 1; }
        o(pre + "}");
        return;
    }
    if (tag == "break") { o(pre + "break;"); return; }
    if (tag == "continue") { o(pre + "continue;"); return; }
    if (tag == "return") {
        let v = "mo_nil()";
        if (s[1] != nil) { v = gen_expr(s[1]); }
        o(pre + "return " + v + ";");
        return;
    }
    if (tag == "index_assign") {
        # ["index_assign", base, idx, op, rhs]
        let b = gen_expr(s[1]);
        let ix = gen_expr(s[2]);
        let v = gen_expr(s[4]);
        if (s[3] == "=") { o(pre + "mo_set_index(" + b + ", (" + ix + ")->i, " + v + ");"); }
        else { o(pre + "mo_set_index(" + b + ", (" + ix + ")->i, " + v + ");"); }
        return;
    }
    o(pre + "/* op */");
}

fn collect_locals_stmts(stmts) {
    let i = 0;
    while (i < len(stmts)) { collect_locals_stmt(stmts[i]); i += 1; }
}

fn collect_locals_stmt(s) {
    let tag = s[0];
    if (tag == "let") { add_local(s[1]); return; }
    if (tag == "block") { collect_locals_stmts(s[1]); return; }
    if (tag == "if") {
        collect_locals_stmts(s[2]);
        collect_locals_stmts(s[3]);
        return;
    }
    if (tag == "while") { collect_locals_stmts(s[2]); return; }
}

fn gen_fn(s) {
    # s = ["fn", name, params, body]
    let name = s[1];
    let params = s[2];
    LOCALS = [];
    let i = 0;
    while (i < len(params)) { add_local(params[i]); i += 1; }
    collect_locals_stmts(s[3]);
    o("static MoVal *fn_" + name + "(MoVal **_a)");
    o("{");
    i = 0;
    while (i < len(params)) {
        o("  MoVal *L_" + params[i] + " = _a[" + str(i) + "];");
        i += 1;
    }
    i = 0;
    while (i < len(s[3])) { gen_stmt(s[3][i], "  "); i += 1; }
    o("  return mo_nil();");
    o("}");
    o("");
    LOCALS = [];
}

fn gen_program_stmts(stmts) {
    let i = 0;
    while (i < len(stmts)) {
        let s = stmts[i];
        if (s[0] != "fn") { gen_stmt(s, "  "); }
        i += 1;
    }
}

fn gen_program(stmts) {
    # 先扫描，手机全局槽
    let i = 0;
    while (i < len(stmts)) { scan_stmt(stmts[i]); i += 1; }

    o("/* generated by moc (Mo compiler in Mo) */");
    o("#include \"mo_rt.h\"");
    o("");
    o("#include <stdarg.h>");
    o("");
    # 全局槽
    i = 0;
    while (i < len(GLB)) { o("static MoVal *g_" + GLB[i] + ";"); i += 1; }
    o("");
    # 辅助函数
    o("static MoVal *mo_add(MoVal *a, MoVal *b) {");
    o("  if (a->tag == 3 && b->tag == 3) return mo_str_concat(a, b);");
    o("  if (a->tag == 4 && b->tag == 4) return mo_list_concat(a, b);");
    o("  return mo_int(a->i + b->i);");
    o("}");
    o("static int mo_cmp(MoVal *a, MoVal *b) {");
    o("  if (a->tag == 3 && b->tag == 3) {");
    o("    MoInt n = a->s->len < b->s->len ? a->s->len : b->s->len;");
    o("    int c = memcmp(a->s->s, b->s->s, (size_t)n);");
    o("    if (c) return c;");
    o("    return a->s->len < b->s->len ? -1 : (a->s->len > b->s->len ? 1 : 0);");
    o("  }");
    o("  return a->i < b->i ? -1 : (a->i > b->i ? 1 : 0);");
    o("}");
    o("static MoVal *mo_bi_range_n(MoVal **a, long n) {");
    o("  if (n == 1) return mo_bi_range(0, a[0]->i, 1);");
    o("  if (n == 2) return mo_bi_range(a[0]->i, a[1]->i, 1);");
    o("  return mo_bi_range(a[0]->i, a[1]->i, a[2]->i);");
    o("}");
    o("static MoVal *mo_bi_max_n(MoVal **a, long n) {");
    o("  MoVal *m = a[0]; for (long i = 1; i < n; i++) if (a[i]->i > m->i) m = a[i];");
    o("  return m;");
    o("}");
    o("static MoVal *mo_bi_min_n(MoVal **a, long n) {");
    o("  MoVal *m = a[0]; for (long i = 1; i < n; i++) if (a[i]->i < m->i) m = a[i];");
    o("  return m;");
    o("}");
    o("static void mo_set_index(MoVal *b, MoInt i, MoVal *v) {");
    o("  if (b->tag == 4) { MoInt k = i; if (k < 0) k += b->l->len; b->l->items[k] = v; }");
    o("}");
    o("");
    # 函数原型
    i = 0;
    while (i < len(stmts)) {
        if (stmts[i][0] == "fn") { o("static MoVal *fn_" + stmts[i][1] + "(MoVal **_a);"); }
        i += 1;
    }
    o("");
    # 函数体
    i = 0;
    while (i < len(stmts)) {
        if (stmts[i][0] == "fn") { gen_fn(stmts[i]); }
        i += 1;
    }
    # main
    o("int main(int argc, char **argv) {");
    o("  mo_args_set(argc > 1 ? argc - 1 : 0, argv + 1);");
    i = 0;
    while (i < len(stmts)) {
        if (stmts[i][0] == "fn") {
            o("  g_" + stmts[i][1] + " = mo_fn(fn_" + stmts[i][1] + ", \"" + stmts[i][1] + "\");");
        }
        i += 1;
    }
    gen_program_stmts(stmts);
    o("  return 0;");
    o("}");
    return join(OUT, "\n");
}

# ---------------------------------------------------------------
# 入口
# ---------------------------------------------------------------
fn main() {
    let av = $argv;
    if (len(av) < 2) {
        print "usage: moc <input.mo> <output.c>";
        exit(2);
    }
    let src = read_file(av[0]);
    let toks = lex(src);
    let ast = parse_all(toks);
    OUT = [];
    GLB = [];
    let c = gen_program(ast);
    write_file(av[1], c);
}

main();
