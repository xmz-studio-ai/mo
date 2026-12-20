#!/bin/sh
# 墨 (Mo) 测试脚本
#
#   1) 基本语言特性测试
#   2) 错误诊断测试
#   3) 自举测试：native 解释器 == 自举解释器 输出一致
#
# 用法: ./run-tests.sh            （假定 ./mo 已构建）
set -u

MO=./mo
BOOT=bootstrap/mo.mo
PASS=0
FAIL=0

ok()   { PASS=$((PASS + 1)); printf '  ok   %s\n' "$1"; }
bad()  { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }

# 比较 native 输出和期望文本
expect() {
    name=$1; file=$2; want=$3
    got=$($MO run "$file" 2>&1)
    if [ "$got" = "$want" ]; then ok "$name"; else
        bad "$name"; echo "    want: $want"; echo "    got:  $got"
    fi
}

echo "== 解析/执行基本用例 =="
expect test   tests/test.ml  "45"
expect test2  tests/test2.ml "120"
expect test3  tests/test3.ml "0
1
2
30
40"
expect test4  tests/test4.ml "0
1
1
2
3
5
8
13
21
34"

echo
echo "== 源码级特性 =="
$MO run tests/features.mo > /tmp/.mo_feat.out 2>&1
if [ $? -eq 0 ]; then ok "tests/features.mo 运行"; else bad "tests/features.mo 运行"; fi

echo
echo "== 语法错误必须报错 =="
for f in tests/errors/*.mo; do
    [ -e "$f" ] || continue
    if $MO check "$f" >/dev/null 2>&1; then
        bad "should fail: $f"
    else
        ok "rejects: $f"
    fi
done

echo
echo "== 自举测试：native 与自举解释器输出一致 =="
for t in tests/test.ml tests/test2.ml tests/test3.ml tests/test4.ml \
         tests/features.mo; do
    [ -e "$t" ] || continue
    a=$($MO run "$t" 2>&1)
    b=$($MO run "$BOOT" "$t" 2>&1)
    if [ "$a" = "$b" ]; then ok "bootstrap: $t"; else
        bad "bootstrap: $t"
        echo "    native:    $a"
        echo "    bootstrap: $b"
    fi
done

echo
echo "== 自举不动点：自举解释器能解析自身 =="
if $MO run "$BOOT" "$BOOT" >/dev/null 2>&1; then
    ok "bootstrap self-parse"
else
    bad "bootstrap self-parse"
fi

echo

# ---------------------------------------------------------------
# 编译测试：mo compile -> C -> clang -> 可执行
# ---------------------------------------------------------------
CC=${CC:-clang}
SIGN=ldid
ENT="$HOME/workspace/share/entitlements.plist"
sign() { if [ -x "$(command -v $SIGN 2>/dev/null)" ] && [ -f "$ENT" ]; then $SIGN -S"$ENT" "$1" 2>/dev/null; fi; }

echo
echo "== 编译：mo compile tests/*.ml 与解释器输出一致 =="
for t in tests/test.ml tests/compilable.mo; do
    [ -e "$t" ] || continue
    $MO compile "$t" /tmp/.mo_t.c >/dev/null 2>&1 || { bad "compile $t"; continue; }
    if ! $CC -std=c99 -O0 -Irt /tmp/.mo_t.c rt/mo_rt.c -o /tmp/.mo_t 2>/dev/null; then
        bad "clang $t"; continue
    fi
    sign /tmp/.mo_t
    a=$($MO run "$t" 2>&1)
    b=$(/tmp/.mo_t 2>&1)
    if [ "$a" = "$b" ]; then ok "compiled: $t"; else
        bad "compiled: $t"
    fi
done
rm -f /tmp/.mo_t /tmp/.mo_t.c

# ---------------------------------------------------------------
# 编译自举：Mo 写的编译器 moc.mo 编译自身 -> 不动点
# ---------------------------------------------------------------
echo
echo "== 编译自举：moc.mo 编译 moc.mo -> 不动点 =="
MOC=bootstrap/moc.mo
if [ -e "$MOC" ]; then
    # stage 1: 解释器跑 moc.mo 编译 moc.mo 自己
    if $MO run "$MOC" "$MOC" /tmp/.moc_1.c >/dev/null 2>&1; then
        # stage 2: clang 编译出 moc_v1
        if $CC -std=c99 -O0 -Irt /tmp/.moc_1.c rt/mo_rt.c -o /tmp/.moc_v1 2>/dev/null; then
            sign /tmp/.moc_v1
            # stage 3: moc_v1 编译 moc.mo 自己
            if /tmp/.moc_v1 "$MOC" /tmp/.moc_2.c >/dev/null 2>&1; then
                if diff -q /tmp/.moc_1.c /tmp/.moc_2.c >/dev/null 2>&1; then
                    ok "bootstrap fixed point: moc1.c == moc2.c"
                else
                    bad "bootstrap fixed point (diff)"
                fi
                # 用 moc_v1 编译测试程序
                if /tmp/.moc_v1 tests/test.ml /tmp/.moc_t.c >/dev/null 2>&1 && \
                   $CC -std=c99 -O0 -Irt /tmp/.moc_t.c rt/mo_rt.c -o /tmp/.moc_t 2>/dev/null; then
                    sign /tmp/.moc_t
                    got=$(/tmp/.moc_t 2>&1)
                    if [ "$got" = "45" ]; then ok "moc_v1 compiles tests/test.ml -> 45"; else
                        bad "moc_v1 compiles tests/test.ml (got $got)"
                    fi
                else
                    bad "moc_v1 compiles tests/test.ml (build)"
                fi
            else
                bad "moc_v1 compiles moc.mo"
            fi
        else
            bad "clang moc1.c"
        fi
    else
        bad "mo run moc.mo moc.mo"
    fi
fi
rm -f /tmp/.moc_1.c /tmp/.moc_2.c /tmp/.moc_t.c /tmp/.moc_t
rm -f /tmp/.mo_feat.out /tmp/.moc_v1

echo
if [ $FAIL -eq 0 ]; then
    echo "TOTAL: ALL PASS ($PASS tests)"
    exit 0
else
    echo "TOTAL: $FAIL FAILED / $PASS passed"
    exit 1
fi
