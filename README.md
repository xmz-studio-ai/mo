# 墨 (Mo) —— 一门小巧的动态类型脚本语言

> **名字**：墨 / **Mo**　**扩展名**：`.mo`
> 取名「墨」：书写语言的一滴墨 —— 小而深，能写尽想法。

Mo 是一门用 **C++17** 实现的动态类型脚本语言：整数、UTF-8 字节串、布尔、nil、函数、
列表；支持函数、递归、闭包、`if/else if/else`、`while`、`break/continue`、
以及 `print`、列表/字符串下标与切片等。

除 C++ 解释器之外还附带一个 **用 Mo 自己写的 Mo 解释器**（`bootstrap/mo.mo`），
实现了 **自举**（见下文）。

---

## 快速开始

```sh
make                    # 构建 ./mo （自动用 ldid 签名，见「本机说明」）
./mo run tests/test.ml  # 运行脚本
./mo repl               # 交互式
./mo check file.mo      # 只做词法/语法检查
./mo compile file.mo    # Mo -> C（再 clang 成原生可执行）
./mo version            # 版本
./run-tests.sh          # 全部测试（含编译与编译自举）
```

## 语言导览

```mo
# 注释：`#` 行注释、`//` 行注释、/* 块注释 */

let x = 42;
let name = "墨";
let flags = [true, false, nil];

fn fib(n) {
    if (n < 2) { return n; }
    return fib(n - 1) + fib(n - 2);
}
print fib(15);              # 610

# 闭包
fn counter() {
    let i = 0;
    fn inc() { i += 1; return i; }
    return inc;
}
let c = counter();
print c(), c(), c();        # 1 2 3

# 字符串：下标 / 切片 / 拼接 / 比较
let s = "hello, world";
print s[0], s[-1], s[0:5], s[-5:];   # h d hello world
print s + "!", "a" < "b";

# 列表：下标 / 切片 / 拼接 / 内置
let xs = [1, 2, 3];
push(xs, 4);  print xs, len(xs), xs[1:3];   # [1,2,3,4] 4 [2,3]

# while / break / continue
let t = 0; let k = 0;
while (k < 10) {
    k += 1;
    if (k % 2 == 0) { continue; }
    if (k > 7) { break; }
    t += k;
}
print t;                    # 16
```

### 语法要点

- **声明**：`let x = expr;`（`let x;` 也合法，值为 nil）。对未声明的名字赋值会隐式创建。
- **函数**：`fn name(a, b) { ... }`，用 `return` 返回值。
  函数是一等值：可以赋给变量、作为返回值（闭包）。
- **表达式**：`+ - * / %`、`== != < <= > >=`、`&& || !`（短路）、一元 `-`、
  调用 `f(...)`、下标 `x[i]`、切片 `x[a:b]`（支持负索引与省略端点）、
  列表字面量 `[...]`。
- **语句**：`let` / `fn` / `if` / `while` / `break` / `continue` / `return` /
  `print`（可多个逗号分隔表达式）/ 表达式语句。块 `{ ... }` 有独立作用域。
- **值**：`int`(64 位)、`string`(UTF-8 字节串)、`bool`、`nil`、`list`、`function`。
  真值：`nil`、`false`、`0`、`""`、`[]` 为假，其余为真。
- **相等**：不同类型不相等（`true == 1` 是 `false`）。列表按元素比较。

### 内置函数

| 函数 | 说明 |
|---|---|
| `len(x)` | 字符串/列表长度 |
| `str(x)` / `int(x)` / `type(x)` | 转换与类型名 |
| `push(l, v)` / `pop(l)` | 列表追加/弹出 |
| `range(n)` / `range(a, b)` / `range(a, b, step)` | 生成整数列表 |
| `substr(s, i[, j])` | 子串 |
| `ord(s)` / `chr(i)` | 字符 ↔ 码点（按字节） |
| `split(s, sep)` / `join(l, sep)` | 切分/拼接 |
| `abs(i)` / `max(...)` / `min(...)` | 数值 |
| `print(...)` | 打印（空格分隔，换行） |
| `assert(cond[, msg])` | 断言 |
| `clock()` | 毫秒计时 |
| `exit(code)` | 退出 |
| `read_file(p)` / `write_file(p, s)` | 读写文件（宿主能力） |
| `env(name)` | 读环境变量，找不到返回 nil |
| `args()` | 脚本参数列表（同 `$argv`） |

`$argv` 是宿主注入的全局变量：`mo run f.mo a b` 时 `$argv == ["a", "b"]`。

---

## 编译与「编译自举」

Mo 不只是解释执行：`mo compile` 会把 Mo 源码**编译成 C**，再用 clang 变成
真正的可执行文件。

```sh
./mo compile tests/test.ml out.c      # Mo -> C
clang -std=c99 -O1 -Irt out.c rt/mo_rt.c -o test && ./test   # -> 原生可执行, 45
```

运行时在 `rt/mo_rt.h` / `rt/mo_rt.c`（C99）：值表示是 `MoVal *`（tag 区分
nil/int/bool/str/list/fn）。

`bootstrap/moc.mo` 是 **用 Mo 语言本身写的 Mo→C 编译器**（词法 + 递归下降/Pratt
解析器 + C 代码生成，约 900 行）。**自举**流程如下：

```sh
# 1) 用 C++ 解释器运行 moc.mo，编译 moc.mo 自己  -> self1.c
./mo run bootstrap/moc.mo bootstrap/moc.mo self1.c
# 2) 把 self1.c 编译成原生可执行的 Mo 编译器 moc_v1
clang -std=c99 -O1 -Irt self1.c rt/mo_rt.c -o moc_v1
# 3) 用 moc_v1 编译 moc.mo 自己               -> self2.c
./moc_v1 bootstrap/moc.mo self2.c
# 4) 不动点：self1.c == self2.c   （逐字节相同）
diff self1.c self2.c && echo "bootstrap fixed point OK"
```

第 3 步的 `moc_v1` **是 Mo 编译器自己编译出来的**（不是 C++ 版 `mo`），
它再编译 moc.mo 得到的 C 与第 1 步**逐字节一致** —— 这是**编译自举不动点**
（和 GCC 自举是同一个判据）。`run-tests.sh` 里自动跑这个流程，并再多验一代
（`moc_v1` → `moc_v2`，仍与 `self1.c` 相同）。

编译子集（`src/compile.cpp` 与 `bootstrap/moc.mo` 都实现）：
顶层 `fn`、`let`、赋值/复合赋值、`if/else`、`while`、`break`/`continue`/
`return`、算术/比较/逻辑、字符串与列表（含下标/切片）、内置调用、
`$argv`、`read_file`/`write_file`。**不支持闭包**（闭包捕获环境在编译目标里
不做，靠解释器/解释器自举那条路）。

### 解释器自举（补充）

`bootstrap/mo.mo` 是一个 **用 Mo 写的 Mo 解释器**（约 1000 行，词法 + 解析器
+ 树遍历求值器）。它可以：

```sh
./mo run bootstrap/mo.mo tests/test.ml     # 自举解释器跑测试 → 与 native 输出一致
./mo run bootstrap/mo.mo bootstrap/mo.mo   # 自举解释器解析并执行自身源码
```

`run-tests.sh` 会比较 native 解释器与自举解释器在 5 个程序上的输出逐字节一致。

**边界说明**：自举解释说器不实现「调用宿主函数」（`read_file`、`env` 等）——
Mo 语言里没有「调用宿主 native 函数值」的语法，所以那一层不在自举范围内。
