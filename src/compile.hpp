/*
 * compile.hpp -- 墨 (Mo) 源 → C 编译器（用于 `mo compile` 与自举对比）
 */
#ifndef MO_COMPILE_HPP
#define MO_COMPILE_HPP

#include "mo.hpp"

namespace mo {

/* 把已解析的程序编译成 C 源码（可读，缩进 2 空格）。
 * 只支持「可编译子集」：顶层 fn（无嵌套闭包）、let、if/while、
 * 算术/比较/逻辑、字符串/列表、内置调用、print、return、break/continue。 */
std::string compile_to_c(Program *p, const char *src_name);

} // namespace mo

#endif
