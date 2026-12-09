#include "koopa_generator.h"
#include "koopa.h"
#include <iostream>
#include <string>
#include <cassert>
#include <vector>
#include <unordered_map>

static std::string asm_out = "";
static std::vector<std::string> reg_pool = {
    "t0", "t1", "t2", "t3", "t4", "t5", "t6", 
    "a1", "a2", "a3", "a4", "a5", "a6", "a7"
};
static int reg_top = 0; 
static std::unordered_map<std::string, std::string> var_to_reg;
static std::unordered_map<std::string, int> stack_map;
static int current_stack_offset = 0;

std::string alloc_reg() {
    if (reg_top >= reg_pool.size()) {
        reg_top = 0; 
    }
    return reg_pool[reg_top++];
}

// 终极获取名字函数：如果 name 为空，就用内存地址替代
std::string get_val_name(koopa_raw_value_t v) {
    if (v->name && v->name[0] != '\0') {
        return std::string(v->name);
    }
    return "val_" + std::to_string(reinterpret_cast<uintptr_t>(v));
}

int get_stack_offset(const std::string& name) {
    if (stack_map.find(name) == stack_map.end()) {
        current_stack_offset += 4;
        stack_map[name] = current_stack_offset;
    }
    return stack_map[name];
}

std::string clean_label(const std::string& name) {
    if (name.empty()) return "";
    if (name[0] == '%' || name[0] == '@') {
        return name.substr(1);
    }
    return name;
}

std::string Visit(const koopa_raw_value_t &value);
std::string Visit(const koopa_raw_integer_t &integer);
std::string Visit(const koopa_raw_binary_t &binary);
void Visit(const koopa_raw_return_t &ret);
void Visit(const koopa_raw_basic_block_t &bb);
void Visit(const koopa_raw_function_t &func);
void Visit(const koopa_raw_program_t &program);

std::string Visit(const koopa_raw_value_t &value) {
    std::string name = get_val_name(value);
    if (var_to_reg.count(name)) {
        return var_to_reg[name];
    }
    switch (value->kind.tag) {
        case KOOPA_RVT_INTEGER:
            return Visit(value->kind.data.integer);
        case KOOPA_RVT_BINARY:
            return Visit(value->kind.data.binary);
        default:
            std::string fallback_reg = alloc_reg();
            asm_out += "  li " + fallback_reg + ", 0\n";
            return fallback_reg;
    }
}

std::string Visit(const koopa_raw_integer_t &integer) {
    std::string reg = alloc_reg();
    asm_out += "  li " + reg + ", " + std::to_string(integer.value) + "\n";
    return reg;
}

std::string Visit(const koopa_raw_binary_t &binary) {
    std::string lhs_reg = Visit(binary.lhs);
    std::string rhs_reg = Visit(binary.rhs);
    std::string res_reg = alloc_reg();

    switch (binary.op) {
        case KOOPA_RBO_ADD: asm_out += "  add " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n"; break;
        case KOOPA_RBO_SUB: asm_out += "  sub " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n"; break;
        case KOOPA_RBO_MUL: asm_out += "  mul " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n"; break;
        case KOOPA_RBO_DIV: asm_out += "  div " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n"; break;
        case KOOPA_RBO_MOD: asm_out += "  rem " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n"; break;
        case KOOPA_RBO_LT:  asm_out += "  slt " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n"; break;
        case KOOPA_RBO_GT:  asm_out += "  slt " + res_reg + ", " + rhs_reg + ", " + lhs_reg + "\n"; break;
        case KOOPA_RBO_LE:  
            asm_out += "  slt " + res_reg + ", " + rhs_reg + ", " + lhs_reg + "\n";
            asm_out += "  xori " + res_reg + ", " + res_reg + ", 1\n"; break;
        case KOOPA_RBO_GE:  
            asm_out += "  slt " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n";
            asm_out += "  xori " + res_reg + ", " + res_reg + ", 1\n"; break;
        case KOOPA_RBO_EQ:  
            asm_out += "  xor " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n";
            asm_out += "  seqz " + res_reg + ", " + res_reg + "\n"; break;
        /* 【新增】ne（不等于）：前端把 != 的取反和 && / || 的真假化都翻译成了 ne，
           之前这里没有对应 case，会掉进 default 被当成 add，导致逻辑运算结果错误
           （例如 03_complex_const 里 x 被算成 6 而不是 1，最终返回 -1，退出码 255）。 */
        case KOOPA_RBO_NOT_EQ:
            asm_out += "  xor " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n";
            asm_out += "  snez " + res_reg + ", " + res_reg + "\n"; break;
        case KOOPA_RBO_AND: asm_out += "  and " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n"; break;
        case KOOPA_RBO_OR:  asm_out += "  or " + res_reg + ", " + lhs_reg + ", " + rhs_reg + "\n"; break;
        default:
            /* 【修改】以前这里默认发 add，会把「还没实现的运算」静默伪装成加法，问题很难发现。
               现在显式报错到 stderr 并断言失败，让缺实现的情况在编译期就暴露出来，
               而不是产出一段能汇编、但结果错误的汇编代码。 */
            std::cerr << "[koopa_generator] unsupported binary op: "
                      << static_cast<int>(binary.op) << std::endl;
            assert(false && "unsupported binary op");
            break;
    }
    return res_reg;
}

void ProcessInstruction(const koopa_raw_value_t &inst) {
    std::string name = get_val_name(inst);
    
    if (inst->kind.tag == KOOPA_RVT_BINARY) {
        std::string res_reg = Visit(inst->kind.data.binary);
        var_to_reg[name] = res_reg;
    } else if (inst->kind.tag == KOOPA_RVT_ALLOC) {
        int offset = get_stack_offset(name);
        var_to_reg[name] = std::to_string(offset); 
    } else if (inst->kind.tag == KOOPA_RVT_STORE) {
        std::string val_reg = Visit(inst->kind.data.store.value);
        std::string dest_name = get_val_name(inst->kind.data.store.dest);
        int offset = get_stack_offset(dest_name);
        asm_out += "  sw " + val_reg + ", " + std::to_string(offset) + "(sp)\n";
    } else if (inst->kind.tag == KOOPA_RVT_LOAD) {
        std::string src_name = get_val_name(inst->kind.data.load.src);
        int offset = get_stack_offset(src_name);
        std::string reg = alloc_reg();
        asm_out += "  lw " + reg + ", " + std::to_string(offset) + "(sp)\n";
        var_to_reg[name] = reg;
    }
}

void Visit(const koopa_raw_return_t &ret) {
    if (ret.value) {
        if (ret.value->kind.tag == KOOPA_RVT_INTEGER) {
            asm_out += "  li a0, " + std::to_string(ret.value->kind.data.integer.value) + "\n";
        } else {
            std::string ret_name = get_val_name(ret.value);
            std::string ret_reg = "";
            if (var_to_reg.count(ret_name)) {
                ret_reg = var_to_reg[ret_name];
            } else {
                ret_reg = Visit(ret.value);
            }
            
            if (ret_reg != "a0" && ret_reg != "") {
                if (isdigit(ret_reg[0])) {
                    int offset = std::stoi(ret_reg);
                    asm_out += "  lw a0, " + std::to_string(offset) + "(sp)\n";
                } else {
                    asm_out += "  mv a0, " + ret_reg + "\n";
                }
            }
        }
    }
    asm_out += "  ret\n";
}

void Visit(const koopa_raw_basic_block_t &bb) {
    if (bb->name) {
        asm_out += clean_label(bb->name) + ":\n";
    }
    for (size_t i = 0; i < bb->insts.len; ++i) {
        koopa_raw_value_t inst = (koopa_raw_value_t) bb->insts.buffer[i];
        if (inst->kind.tag == KOOPA_RVT_RETURN) {
            Visit(inst->kind.data.ret);
        } else if (inst->kind.tag == KOOPA_RVT_BRANCH) {
            std::string cond_reg = Visit(inst->kind.data.branch.cond);
            std::string true_bb = clean_label(inst->kind.data.branch.true_bb->name);
            std::string false_bb = clean_label(inst->kind.data.branch.false_bb->name);
            asm_out += "  bnez " + cond_reg + ", " + true_bb + "\n";
            asm_out += "  j " + false_bb + "\n";
        } else if (inst->kind.tag == KOOPA_RVT_JUMP) {
            std::string target_bb = clean_label(inst->kind.data.jump.target->name);
            asm_out += "  j " + target_bb + "\n";
        } else {
            ProcessInstruction(inst);
        }
    }
}

void Visit(const koopa_raw_function_t &func) {
    std::string name = clean_label(func->name);
    asm_out += "  .text\n  .globl " + name + "\n" + name + ":\n";
    
    current_stack_offset = 0;
    stack_map.clear();
    reg_top = 0; 
    var_to_reg.clear(); 

    asm_out += "  addi sp, sp, -256\n";
    asm_out += "  sw ra, 252(sp)\n"; 
    
    for (size_t j = 0; j < func->bbs.len; ++j) {
        koopa_raw_basic_block_t bb = (koopa_raw_basic_block_t) func->bbs.buffer[j];
        Visit(bb);
    }
    
    asm_out += "  lw ra, 252(sp)\n";
    asm_out += "  addi sp, sp, 256\n";
}

void Visit(const koopa_raw_program_t &program) {
    for (size_t i = 0; i < program.funcs.len; ++i) {
        koopa_raw_function_t func = (koopa_raw_function_t) program.funcs.buffer[i];
        Visit(func);
    }
}

std::string generate_riscv(const std::string& koopa_ir) {
    asm_out.clear();
    reg_top = 0;
    var_to_reg.clear();
    stack_map.clear();

    koopa_program_t program;
    if (koopa_parse_from_string(koopa_ir.c_str(), &program) != KOOPA_EC_SUCCESS) {
        return "";
    }
    koopa_raw_program_builder_t builder = koopa_new_raw_program_builder();
    koopa_raw_program_t raw = koopa_build_raw_program(builder, program);
    koopa_delete_program(program);

    Visit(raw);

    koopa_delete_raw_program_builder(builder);
    return asm_out;
}