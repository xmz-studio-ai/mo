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
# 求值器
#
# 环境：scope 是一个列表，元素是 [name, value]；
#       env 是 scope 的列表（由外到内）。查找时从后往前。
# 为了能在赋值时更新，scope 直接是可变列表，绑定也是可变 2 元素列表。
# ---------------------------------------------------------------

fn new_scope() { return []; }
fn env_new(parent) { return [parent]; }  # 这里其实直接把 parent 包进来

# 在 scope 中找 [name,val]；找不到返回 nil
fn scope_find(sc, name) {
    let i = len(sc) - 1;
    while (i >= 0) {
        if (sc[i][0] == name) { return sc[i]; }
        i -= 1;
    }
    return nil;
}

# 从 env 链找
fn env_lookup(env, name) {
    let i = len(env) - 1;
    while (i >= 0) {
        let b = scope_find(env[i], name);
        if (b != nil) { return b; }
        i -= 1;
    }
    return nil;
}

fn env_define(sc, name, v) {
    let b = scope_find(sc, name);
    if (b != nil) {
        b[1] = v;
        return b;
    }
    let nb = [name, v];
    push(sc, nb);
    return nb;
}

# ---------------------------------------------------------------
# 控制流：用全局变量存结果（简单）
#   返回值/break/continue 通过全局变量 FLOW 表达
# ---------------------------------------------------------------
let FLOW = 0;   # 0 正常, 1 break, 2 continue, 3 return
let RETV = nil;

fn flow_reset() { FLOW = 0; RETV = nil; }

# ---------------------------------------------------------------
# 表达式求值
# ---------------------------------------------------------------
fn eval_expr(env, e) {
    let tag = e[0];
    if (tag == "int") { return e[1]; }
    if (tag == "str") { return e[1]; }
    if (tag == "bool") { return e[1] == 1; }
    if (tag == "nil") { return nil; }
    if (tag == "var") {
        let b = env_lookup(env, e[1]);
        if (b != nil) { return b[1]; }
        # 名字可能是内置函数：把 ["builtin", name] 用作第一类值
        if (is_builtin(e[1])) { return ["builtin", e[1]]; }
        print "mo.mo: runtime error: undefined variable '" + e[1] + "'";
        exit(1);
    }
    if (tag == "un") {
        let v = eval_expr(env, e[2]);
        if (e[1] == "-") { return -v; }
        return !v;
    }
    if (tag == "bin") { return eval_bin(env, e); }
    if (tag == "assign") {
        let v = eval_expr(env, e[3]);
        let name = e[1];
        let op = e[2];
        let b = env_lookup(env, name);
        if (b != nil) {
            if (op == "=") { b[1] = v; }
            else if (op == "+=") { b[1] = b[1] + v; }
            else if (op == "-=") { b[1] = b[1] - v; }
            else if (op == "*=") { b[1] = b[1] * v; }
            else if (op == "/=") { b[1] = b[1] / v; }
            else if (op == "%=") { b[1] = b[1] % v; }
            return b[1];
        }
        if (op != "=") {
            print "mo.mo: runtime error: undefined variable '" + name + "'";
            exit(1);
        }
        env_define(env[len(env) - 1], name, v);
        return v;
    }
    if (tag == "index") { return eval_index(env, e); }
    if (tag == "slice") { return eval_slice(env, e); }
    if (tag == "list") {
        let out = [];
        let items = e[1];
        let i = 0;
        while (i < len(items)) { push(out, eval_expr(env, items[i])); i += 1; }
        return out;
    }
    if (tag == "call") { return eval_call(env, e[1], e[2]); }
    if (tag == "call_expr") {
        let f = eval_expr(env, e[1]);
        let args = [];
        let xs = e[2];
        let i = 0;
        while (i < len(xs)) { push(args, eval_expr(env, xs[i])); i += 1; }
        return call_fn_val(env, f, args);
    }
    if (tag == "index_assign") { return eval_index_assign(env, e); }
    print "mo.mo: cannot eval " + tag;
    exit(1);
    return nil;
}

fn eval_bin(env, e) {
    let op = e[1];
    # 短路
    if (op == "&&") {
        let l = eval_expr(env, e[2]);
        if (!truthy(l)) { return 0 == 1; }
        return truthy(eval_expr(env, e[3]));
    }
    if (op == "||") {
        let l = eval_expr(env, e[2]);
        if (truthy(l)) { return 0 == 0; }
        return truthy(eval_expr(env, e[3]));
    }
    let l = eval_expr(env, e[2]);
    let r = eval_expr(env, e[3]);
    if (op == "==") { return eqv(l, r); }
    if (op == "!=") { return !eqv(l, r); }
    if (type(l) == "string" && type(r) == "string") {
        if (op == "+") { return l + r; }
        if (op == "<") { return l < r; }
        if (op == "<=") { return l <= r; }
        if (op == ">") { return l > r; }
        if (op == ">=") { return l >= r; }
    }
    if (extra_is_list(l) && extra_is_list(r) && op == "+") {
        let out = [];
        let i = 0;
        while (i < len(l)) { push(out, l[i]); i += 1; }
        i = 0;
        while (i < len(r)) { push(out, r[i]); i += 1; }
        return out;
    }
    if (op == "+") { return l + r; }
    if (op == "-") { return l - r; }
    if (op == "*") { return l * r; }
    if (op == "/") { return l / r; }
    if (op == "%") { return l % r; }
    if (op == "<") { return l < r; }
    if (op == "<=") { return l <= r; }
    if (op == ">") { return l > r; }
    if (op == ">=") { return l >= r; }
    print "mo.mo: unknown op " + op;
    exit(1);
    return nil;
}

fn truthy(v) {
    if (v == nil) { return 0 == 1; }
    if (v == false) { return 0 == 1; }
    if (v == true) { return 0 == 0; }
    if (type(v) == "int") { return v != 0; }
    if (type(v) == "string") { return len(v) > 0; }
    if (type(v) == "list") { return len(v) > 0; }
    return 0 == 0;
}

fn eqv(a, b) {
    if (type(a) == "list" && type(b) == "list") {
        if (len(a) != len(b)) { return 0 == 1; }
        let i = 0;
        while (i < len(a)) {
            if (!eqv(a[i], b[i])) { return 0 == 1; }
            i += 1;
        }
        return 0 == 0;
    }
    return a == b;
}

fn extra_is_list(v) { return type(v) == "list"; }

fn eval_index(env, e) {
    let base = eval_expr(env, e[1]);
    let idx = eval_expr(env, e[2]);
    return base[idx];
}

fn eval_slice(env, e) {
    let base = eval_expr(env, e[1]);
    if (type(base) == "string") {
        let n = len(base);
        let lo = 0;
        let hi = n;
        if (e[2] != nil) { lo = eval_expr(env, e[2]); }
        if (e[3] != nil) { hi = eval_expr(env, e[3]); }
        if (lo < 0) { lo = lo + n; }
        if (hi < 0) { hi = hi + n; }
        if (lo < 0) { lo = 0; }
        if (hi > n) { hi = n; }
        if (hi < lo) { hi = lo; }
        return base[lo:hi];
    }
    # list
    let n = len(base);
    let lo = 0;
    let hi = n;
    if (e[2] != nil) { lo = eval_expr(env, e[2]); }
    if (e[3] != nil) { hi = eval_expr(env, e[3]); }
    if (lo < 0) { lo = lo + n; }
    if (hi < 0) { hi = hi + n; }
    if (lo < 0) { lo = 0; }
    if (hi > n) { hi = n; }
    if (hi < lo) { hi = lo; }
    let out = [];
    let i = lo;
    while (i < hi) { push(out, base[i]); i += 1; }
    return out;
}

fn eval_index_assign(env, e) {
    # ["index_assign", base_expr, idx_expr, op, rhs_expr]
    let base = eval_expr(env, e[1]);
    let idx = eval_expr(env, e[2]);
    let op = e[3];
    let v = eval_expr(env, e[4]);
    if (op == "=") { base[idx] = v; }
    else if (op == "+=") { base[idx] = base[idx] + v; }
    else if (op == "-=") { base[idx] = base[idx] - v; }
    else if (op == "*=") { base[idx] = base[idx] * v; }
    else if (op == "/=") { base[idx] = base[idx] / v; }
    else if (op == "%=") { base[idx] = base[idx] % v; }
    return base[idx];
}

# ---------------------------------------------------------------
# 调用
# ---------------------------------------------------------------
let BI = ["len", "str", "int", "type", "push", "pop", "range", "exit",
          "assert", "substr", "ord", "chr", "split", "join", "abs",
          "max", "min", "clock", "print"];

fn is_builtin(name) {
    let i = 0;
    while (i < len(BI)) {
        if (BI[i] == name) { return 1; }
        i += 1;
    }
    return 0;
}

fn call_fn_val(env, f, args) {
    # f 是 ["fn", params, body, captured_env] 或 ["builtin", name]
    if (type(f) == "list" && len(f) > 0 && f[0] == "builtin") {
        return call_builtin(f[1], args);
    }
    if (type(f) != "list" || f[0] != "fn") {
        print "mo.mo: runtime error: value is not callable";
        exit(1);
    }
    let params = f[1];
    let body = f[2];
    let captured = f[3];
    if (len(args) != len(params)) {
        print "mo.mo: runtime error: function expects " + str(len(params)) +
              " arguments, got " + str(len(args));
        exit(1);
    }
    # 新环境：captured 的拷贝 + 新 scope
    let newenv = [];
    let i = 0;
    while (i < len(captured)) { push(newenv, captured[i]); i += 1; }
    let sc = new_scope();
    push(newenv, sc);
    i = 0;
    while (i < len(params)) {
        push(sc, [params[i], args[i]]);
        i += 1;
    }
    flow_reset();
    exec_stmts(newenv, body);
    let rv = nil;
    if (FLOW == 3) { rv = RETV; }
    flow_reset();
    return rv;
}

fn eval_call(env, name, arg_exprs) {
    let args = [];
    let i = 0;
    while (i < len(arg_exprs)) {
        push(args, eval_expr(env, arg_exprs[i]));
        i += 1;
    }
    let b = env_lookup(env, name);
    if (b != nil) {
        return call_fn_val(env, b[1], args);
    }
    if (is_builtin(name)) {
        return call_builtin(name, args);
    }
    print "mo.mo: runtime error: undefined function '" + name + "'";
    exit(1);
    return nil;
}

fn call_builtin(name, args) {
    if (name == "len") { return len(args[0]); }
    if (name == "str") { return str(args[0]); }
    if (name == "int") { return int(args[0]); }
    if (name == "type") {
        let v = args[0];
        if (type(v) == "list" && len(v) > 0 &&
            (v[0] == "fn" || v[0] == "builtin")) {
            return "function";
        }
        return type(v);
    }
    if (name == "push") { push(args[0], args[1]); return args[0]; }
    if (name == "pop") { return pop(args[0]); }
    if (name == "range") {
        if (len(args) == 1) { return range(args[0]); }
        if (len(args) == 2) { return range(args[0], args[1]); }
        return range(args[0], args[1], args[2]);
    }
    if (name == "exit") { exit(args[0]); }
    if (name == "assert") {
        if (!truthy(args[0])) {
            print "mo.mo: assertion failed";
            exit(1);
        }
        return nil;
    }
    if (name == "substr") {
        if (len(args) == 2) { return substr(args[0], args[1]); }
        return substr(args[0], args[1], args[2]);
    }
    if (name == "ord") { return ord(args[0]); }
    if (name == "chr") { return chr(args[0]); }
    if (name == "split") { return split(args[0], args[1]); }
    if (name == "join") { return join(args[0], args[1]); }
    if (name == "abs") { return abs(args[0]); }
    if (name == "max") {
        let m = args[0];
        let i = 1;
        while (i < len(args)) {
            if (args[i] > m) { m = args[i]; }
            i += 1;
        }
        return m;
    }
    if (name == "min") {
        let m = args[0];
        let i = 1;
        while (i < len(args)) {
            if (args[i] < m) { m = args[i]; }
            i += 1;
        }
        return m;
    }
    if (name == "clock") { return clock(); }
    if (name == "print") {
        let s = "";
        let i = 0;
        while (i < len(args)) {
            if (i > 0) { s += " "; }
            s += str(args[i]);
            i += 1;
        }
        print s;
        return nil;
    }
    print "mo.mo: unknown builtin " + name;
    exit(1);
    return nil;
}

# ---------------------------------------------------------------
# 语句执行
# ---------------------------------------------------------------
fn exec_stmts(env, stmts) {
    let i = 0;
    while (i < len(stmts)) {
        exec_stmt(env, stmts[i]);
        if (FLOW != 0) { return; }
        i += 1;
    }
}

fn exec_stmt(env, s) {
    let tag = s[0];
    if (tag == "let") {
        let v = nil;
        if (s[2] != nil) { v = eval_expr(env, s[2]); }
        env_define(env[len(env) - 1], s[1], v);
        return;
    }
    if (tag == "fn") {
        let f = ["fn", s[2], s[3], env];
        env_define(env[len(env) - 1], s[1], f);
        return;
    }
    if (tag == "print") {
        let xs = s[1];
        let out = "";
        let i = 0;
        while (i < len(xs)) {
            let v = eval_expr(env, xs[i]);
            if (i > 0) { out += " "; }
            out += to_str(v);
            i += 1;
        }
        print out;
        return;
    }
    if (tag == "exprstmt") {
        eval_expr(env, s[1]);
        return;
    }
    if (tag == "block") {
        let sc = new_scope();
        let env2 = [];
        let i = 0;
        while (i < len(env)) { push(env2, env[i]); i += 1; }
        push(env2, sc);
        exec_stmts(env2, s[1]);
        return;
    }
    if (tag == "if") {
        let c = eval_expr(env, s[1]);
        let branch = s[3];
        if (truthy(c)) { branch = s[2]; }
        let sc = new_scope();
        let env2 = [];
        let i = 0;
        while (i < len(env)) { push(env2, env[i]); i += 1; }
        push(env2, sc);
        exec_stmts(env2, branch);
        return;
    }
    if (tag == "while") {
        while (1) {
            let c = eval_expr(env, s[1]);
            if (!truthy(c)) { break; }
            let sc = new_scope();
            let env2 = [];
            let i = 0;
            while (i < len(env)) { push(env2, env[i]); i += 1; }
            push(env2, sc);
            exec_stmts(env2, s[2]);
            if (FLOW == 1) { FLOW = 0; break; }
            if (FLOW == 2) { FLOW = 0; continue; }
            if (FLOW == 3) { return; }
        }
        return;
    }
    if (tag == "break") { FLOW = 1; return; }
    if (tag == "continue") { FLOW = 2; return; }
    if (tag == "return") {
        if (s[1] != nil) { RETV = eval_expr(env, s[1]); }
        else { RETV = nil; }
        FLOW = 3;
        return;
    }
    print "mo.mo: unknown stmt " + tag;
    exit(1);
}

fn to_str(v) {
    if (v == nil) { return "nil"; }
    if (v == true) { return "true"; }
    if (v == false) { return "false"; }
    if (type(v) == "string") { return v; }
    if (type(v) == "list") {
        let out = "[";
        let i = 0;
        while (i < len(v)) {
            if (i > 0) { out += ", "; }
            if (type(v[i]) == "string") { out += "\"" + v[i] + "\""; }
            else { out += to_str(v[i]); }
            i += 1;
        }
        out += "]";
        return out;
    }
    return str(v);
}

# ---------------------------------------------------------------
# 入口
# ---------------------------------------------------------------
fn run_source(src) {
    let toks = lex(src);
    let ast = parse_all(toks);
    let env = [new_scope()];
    # 给被解释程序准备 $argv：宿主的 $argv 是 [自举解释器自己的参数...]，
    # 被解释程序的 argv 是 $argv[1:]（即脚本文件之后的那些）。
    let a = [];
    let k = 1;
    while (k < len($argv)) {
        push(a, $argv[k]);
        k += 1;
    }
    env_define(env[0], "$argv", a);
    flow_reset();
    exec_stmts(env, ast);
    return env;
}

# 入口：脚本参数从宿主内建变量 $argv 读取。
# 注意：self-bootstrap（自举解释器运行 bootstrap 自身）时，$argv 为空，
# 因此不会进入 main()，只把解释器源码全部解析 + 定义函数。
# 这正是自举演示需要的：它证明自举解释器能完整处理自己的源码。
fn main() {
    if (len($argv) < 1) {
        print "usage: mo run bootstrap/mo.mo <file.mo>";
        exit(2);
    }
    let src = read_file($argv[0]);
    run_source(src);
}

if (len($argv) > 0) { main(); }
