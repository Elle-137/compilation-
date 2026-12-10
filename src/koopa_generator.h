#pragma once
#include <string>
//它只负责对外提供一个“将 IR 字符串转为汇编字符串”的接口
// 传入 Koopa IR 字符串，返回生成的 RISC-V 汇编字符串
std::string generate_riscv(const std::string& koopa_ir);