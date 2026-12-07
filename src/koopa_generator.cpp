#include "koopa_generator.h"
#include "koopa.h"
#include <iostream>
#include <string>
#include <cassert>
//前写在 main.cpp 里的 Visit 函数搬过来。为了把输出变成“返回字符串”而不是“直接打印”，我们引入一个全局的 std::string 来拼接输出（在 Lv3 之前这样写最快最简单）
// 用于拼接生成的汇编代码
static std::string asm_out = "";

// 声明所有 Visit 函数
void Visit(const koopa_raw_program_t &program);
void Visit(const koopa_raw_slice_t &slice);
void Visit(const koopa_raw_function_t &func);
void Visit(const koopa_raw_basic_block_t &bb);
void Visit(const koopa_raw_value_t &value);
void Visit(const koopa_raw_return_t &ret);
void Visit(const koopa_raw_integer_t &integer);

// 访问 raw program
void Visit(const koopa_raw_program_t &program) {
    Visit(program.values);
    Visit(program.funcs);
}

// 访问 raw slice
void Visit(const koopa_raw_slice_t &slice) {
    for (size_t i = 0; i < slice.len; ++i) {
        auto ptr = slice.buffer[i];
        switch (slice.kind) {
            case KOOPA_RSIK_FUNCTION:
                Visit(reinterpret_cast<koopa_raw_function_t>(ptr));
                break;
            case KOOPA_RSIK_BASIC_BLOCK:
                Visit(reinterpret_cast<koopa_raw_basic_block_t>(ptr));
                break;
            case KOOPA_RSIK_VALUE:
                Visit(reinterpret_cast<koopa_raw_value_t>(ptr));
                break;
            default:
                assert(false);
        }
    }
}

// 访问函数
void Visit(const koopa_raw_function_t &func) {
    std::string name = func->name;
    if (!name.empty() && name[0] == '@') {
        name = name.substr(1);
    }
    asm_out += "  .text\n";
    asm_out += "  .globl " + name + "\n";
    asm_out += name + ":\n";
    
    Visit(func->bbs);
}

// 访问基本块
void Visit(const koopa_raw_basic_block_t &bb) {
    Visit(bb->insts);
}

// 访问指令
void Visit(const koopa_raw_value_t &value) {
    const auto &kind = value->kind;
    switch (kind.tag) {
        case KOOPA_RVT_RETURN:
            Visit(kind.data.ret);
            break;
        case KOOPA_RVT_INTEGER:
            Visit(kind.data.integer);
            break;
        default:
            assert(false);
    }
}

// 访问 return 指令
void Visit(const koopa_raw_return_t &ret) {
    if (ret.value) {
        Visit(ret.value);
    }
    asm_out += "  ret\n";
}

// 访问 integer 指令
void Visit(const koopa_raw_integer_t &integer) {
    asm_out += "  li a0, " + std::to_string(integer.value) + "\n";
}

// 对外暴露的入口函数
std::string generate_riscv(const std::string& koopa_ir) {
    asm_out.clear(); // 清理上一次可能残留的结果

    koopa_program_t program;
    if (koopa_parse_from_string(koopa_ir.c_str(), &program) != KOOPA_EC_SUCCESS) {
        std::cerr << "Failed to parse Koopa IR string." << std::endl;
        return "";
    }

    koopa_raw_program_builder_t builder = koopa_new_raw_program_builder();
    koopa_raw_program_t raw = koopa_build_raw_program(builder, program);
    koopa_delete_program(program);

    // 开始遍历生成汇编
    Visit(raw);

    koopa_delete_raw_program_builder(builder);
    return asm_out;
}