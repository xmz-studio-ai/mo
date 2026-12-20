# features.mo -- 特性综合测试
# 输出应当稳定，便于 native 与自举解释器比对

# 算术与优先级
print 1 + 2 * 3, (1 + 2) * 3, 10 - 4 - 3, 2 * 3 % 4;

# 位运算外的比较与逻辑
print 3 < 5, 3 <= 3, 5 > 4, 5 >= 6, 3 == 3, 3 != 4;
print 1 && 1, 1 && 0, 0 || 2, "" || "x";
print !0, !1, !"", !"x", !nil;

# 字符串
let s = "hello, world";
print len(s), s[0], s[-1], s[0:5], s[-5:];
print s + "!", "a" < "b";
print ord("A"), chr(66), substr("abcdef", 2), substr("abcdef", 1, 3);
print split("a:b:c", ":"), join(["x", "y", "z"], "-");
print str(42), str(true), str(nil), str([1, 2]);

# 类型
print type(1), type("x"), type(true), type(nil), type([1]);
print type(len);

# 列表
let xs = [1, 2, 3];
push(xs, 4);
print xs, len(xs), xs[0], xs[-1], xs[1:3];
print pop(xs), xs;
print range(3), range(1, 4), range(0, 10, 3);

# 复合赋值
let n = 10;
n += 5; print n;
n -= 3; print n;
n *= 2; print n;
n /= 4; print n;
n %= 4; print n;

# 函数、递归
fn fact(k) {
    if (k <= 1) { return 1; }
    return k * fact(k - 1);
}
print fact(6);

# 闭包（回忆：闭包捕获的是定义点的环境）
fn counter() {
    let i = 0;
    fn inc() {
        i = i + 1;
        return i;
    }
    return inc;
}
let c = counter();
print c(), c(), c();

# 控制流
let total = 0;
let k = 0;
while (k < 10) {
    k += 1;
    if (k % 2 == 0) { continue; }
    if (k > 7) { break; }
    total += k;
}
print total;

# if/else 链
fn classify(x) {
    if (x < 0) { return "neg"; }
    else if (x == 0) { return "zero"; }
    else { return "pos"; }
}
print classify(-1), classify(0), classify(1);

# 字符串比较
print "abc" == "abc", "abc" != "abd", "aa" < "ab";

# bool <-> int
print true == 1, false == 0;

# 内置
print abs(-7), max(1, 5, 3), min(1, 5, 3);
