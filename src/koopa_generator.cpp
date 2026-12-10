#include "koopa_generator.h"
#include "koopa.h"
#include <iostream>
#include <string>
#include <cassert>
#include <vector>
#include <unordered_map>

static std::string asm_out = "";
std::string Visit(const koopa_raw_value_t &value);
std::string Visit(const koopa_raw_integer_t &integer);
std::string Visit(const koopa_raw_binary_t &binary);
void Visit(const koopa_raw_return_t &ret);
void Visit(const koopa_raw_basic_block_t &bb);
void Visit(const koopa_raw_function_t &func);
void Visit(const koopa_raw_program_t &program);
static std::vector<std::string> reg_pool = {
    "t0", "t1", "t2", "t3", "t4", "t5", "t6", 
    "a1", "a2", "a3", "a4", "a5", "a6", "a7"
};
static int reg_top = 0; 
static std::unordered_map<std::string, std::string> var_to_reg;
static std::unordered_map<std::string, int> stack_map;
static int current_stack_offset = 0;
static int current_frame_size = 0; // 用于在 return 时恢复栈帧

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

// 万能取寄存器函数
std::string load_to_reg(koopa_raw_value_t val) {
    std::string name = get_val_name(val);
    if (var_to_reg.count(name)) {
        std::string loc = var_to_reg[name];
        // 如果记录的是栈偏移（以数字或负号开头），则从栈上 lw 到一个新寄存器
        if (isdigit(loc[0]) || loc[0] == '-') {
            std::string reg = alloc_reg();
            asm_out += "  lw " + reg + ", " + loc + "(sp)\n";
            return reg;
        }
        // 如果记录的就是寄存器名，直接返回
        return loc; 
    }
    // 如果没记录，说明是常数，li 到一个新寄存器
    if (val->kind.tag == KOOPA_RVT_INTEGER) {
        std::string reg = alloc_reg();
        asm_out += "  li " + reg + ", " + std::to_string(val->kind.data.integer.value) + "\n";
        return reg;
    }
    // 其他情况（比如嵌套的表达式），直接调 Visit 兜底
    return Visit(val);
}
int get_stack_offset(const std::string& name) {
    if (stack_map.find(name) == stack_map.end()) {
        current_stack_offset += 4;
        stack_map[name] = current_stack_offset;
    }
    return stack_map[name];
}

void spill_regs_to_stack() {
    for (auto& pair : var_to_reg) {
        const std::string& loc = pair.second;
        if (!loc.empty() && !isdigit(static_cast<unsigned char>(loc[0])) && loc[0] != '-') {
            int offset = get_stack_offset(pair.first);
            asm_out += "  sw " + loc + ", " + std::to_string(offset) + "(sp)\n";
            pair.second = std::to_string(offset);
        }
    }
    reg_top = 0;
}


std::string clean_label(const std::string& name) {
    if (name.empty()) return "";
    if (name[0] == '%' || name[0] == '@') {
        return name.substr(1);
    }
    return name;
}



std::string Visit(const koopa_raw_value_t &value) {
    std::string name = get_val_name(value);
    if (var_to_reg.count(name)) {
        std::string loc = var_to_reg[name];
        if (isdigit(loc[0]) || loc[0] == '-') {
            std::string reg = alloc_reg();
            asm_out += "  lw " + reg + ", " + loc + "(sp)\n";
            return reg;
        }
        return loc; 
    }
    
    switch (value->kind.tag) {
        case KOOPA_RVT_INTEGER:
            return Visit(value->kind.data.integer);
        case KOOPA_RVT_BINARY:
            return Visit(value->kind.data.binary);
        case KOOPA_RVT_CALL: {
            spill_regs_to_stack();
            koopa_raw_call_t call = value->kind.data.call;
            std::string func_name = clean_label(call.callee->name);
            
            std::vector<int> arg_offsets;
            for (size_t i = 0; i < call.args.len; ++i) {
                koopa_raw_value_t arg = (koopa_raw_value_t)call.args.buffer[i];
                std::string arg_reg = Visit(arg); 
                int arg_off = get_stack_offset(name + "_arg_" + std::to_string(i));
                asm_out += "  sw " + arg_reg + ", " + std::to_string(arg_off) + "(sp)\n"; 
                arg_offsets.push_back(arg_off);
            }
            
            for (size_t i = 0; i < call.args.len && i < 8; ++i) {
                asm_out += "  lw a" + std::to_string(i) + ", " + std::to_string(arg_offsets[i]) + "(sp)\n";
            }
            for (size_t i = 8; i < call.args.len; ++i) {
                asm_out += "  lw t0, " + std::to_string(arg_offsets[i]) + "(sp)\n";
                asm_out += "  sw t0, " + std::to_string((i - 8) * 4) + "(sp)\n"; 
            }
            
            asm_out += "  call " + func_name + "\n";
            reg_top = 0; 
            return "a0"; 
        }
        default:
            std::string fallback_reg = alloc_reg();
            asm_out += "  li " + fallback_reg + ", 0\n";
            return fallback_reg;
    }
}

std::string Visit(const koopa_raw_integer_t &integer) {
    std::string reg = alloc_reg();
    asm_out += "  li " + reg + ", " + std::to_string(integer.value) + "\n";
    return reg; // 永远返回寄存器
}

std::string Visit(const koopa_raw_binary_t &binary) {
    // 【核心修复】给每个 binary 节点分配独立的、唯一的栈空间，彻底解决嵌套覆盖！
    int lhs_off = get_stack_offset("bin_lhs_" + std::to_string(reinterpret_cast<uintptr_t>(&binary)));
    int rhs_off = get_stack_offset("bin_rhs_" + std::to_string(reinterpret_cast<uintptr_t>(&binary)));
    
    // 1. 算左边
    std::string lhs_reg = Visit(binary.lhs);
    asm_out += "  sw " + lhs_reg + ", " + std::to_string(lhs_off) + "(sp)\n";
    
    // 2. 算右边
    std::string rhs_reg = Visit(binary.rhs);
    asm_out += "  sw " + rhs_reg + ", " + std::to_string(rhs_off) + "(sp)\n";
    
    // 3. 从各自独立的位置加载
    std::string safe_lhs = alloc_reg();
    std::string safe_rhs = alloc_reg();
    asm_out += "  lw " + safe_lhs + ", " + std::to_string(lhs_off) + "(sp)\n";
    asm_out += "  lw " + safe_rhs + ", " + std::to_string(rhs_off) + "(sp)\n";
    
    std::string res_reg = alloc_reg();
    // 下面的 switch 代码保持不变，只需要把 lhs_reg 和 rhs_reg 替换成 safe_lhs 和 safe_rhs

    switch (binary.op) {
        case KOOPA_RBO_ADD: asm_out += "  add " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n"; break;
        case KOOPA_RBO_SUB: asm_out += "  sub " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n"; break;
        case KOOPA_RBO_MUL: asm_out += "  mul " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n"; break;
        case KOOPA_RBO_DIV: asm_out += "  div " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n"; break;
        case KOOPA_RBO_MOD: asm_out += "  rem " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n"; break;
        case KOOPA_RBO_LT:  asm_out += "  slt " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n"; break;
        case KOOPA_RBO_GT:  asm_out += "  slt " + res_reg + ", " + safe_rhs + ", " + safe_lhs + "\n"; break;
        case KOOPA_RBO_LE:  
            asm_out += "  slt " + res_reg + ", " + safe_rhs + ", " + safe_lhs + "\n";
            asm_out += "  xori " + res_reg + ", " + res_reg + ", 1\n"; break;
        case KOOPA_RBO_GE:  
            asm_out += "  slt " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n";
            asm_out += "  xori " + res_reg + ", " + res_reg + ", 1\n"; break;
        case KOOPA_RBO_EQ:  
            asm_out += "  xor " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n";
            asm_out += "  seqz " + res_reg + ", " + res_reg + "\n"; break;
        case KOOPA_RBO_NOT_EQ:
            asm_out += "  xor " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n";
            asm_out += "  snez " + res_reg + ", " + res_reg + "\n"; break;
        case KOOPA_RBO_AND: asm_out += "  and " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n"; break;
        case KOOPA_RBO_OR:  asm_out += "  or " + res_reg + ", " + safe_lhs + ", " + safe_rhs + "\n"; break;
        default:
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
        std::string val_reg = load_to_reg(inst->kind.data.store.value); 
        std::string dest_name = get_val_name(inst->kind.data.store.dest);
        
        // 如果是全局变量，用 la 把地址加载到寄存器，再存
        if (inst->kind.data.store.dest->kind.tag == KOOPA_RVT_GLOBAL_ALLOC) {
            std::string addr_reg = alloc_reg();
            asm_out += "  la " + addr_reg + ", " + clean_label(dest_name) + "\n";
            asm_out += "  sw " + val_reg + ", 0(" + addr_reg + ")\n";
        } else {
            // 局部变量：直接通过栈帧偏移存
            int offset = get_stack_offset(dest_name);
            asm_out += "  sw " + val_reg + ", " + std::to_string(offset) + "(sp)\n";
        }
    } else if (inst->kind.tag == KOOPA_RVT_LOAD) {
        std::string src_name = get_val_name(inst->kind.data.load.src);
        std::string reg = alloc_reg();
        
        // 如果是全局变量，用 la 把地址加载到寄存器，再读
        if (inst->kind.data.load.src->kind.tag == KOOPA_RVT_GLOBAL_ALLOC) {
            asm_out += "  la " + reg + ", " + clean_label(src_name) + "\n";
            asm_out += "  lw " + reg + ", 0(" + reg + ")\n";
        } else {
            // 局部变量：直接通过栈帧偏移读
            int offset = get_stack_offset(src_name);
            asm_out += "  lw " + reg + ", " + std::to_string(offset) + "(sp)\n";
        }
        var_to_reg[name] = reg;
    } else if (inst->kind.tag == KOOPA_RVT_CALL) {
        // 发起调用（直接复用 Visit 里的逻辑，返回 a0）
        std::string res_reg = Visit(inst);
        int offset = get_stack_offset(name); 
        asm_out += "  sw " + res_reg + ", " + std::to_string(offset) + "(sp)\n";
        var_to_reg[name] = std::to_string(offset);
    }
}

void Visit(const koopa_raw_return_t &ret) {
    if (ret.value) {
        // load_to_reg 会自动处理整数、局部变量和寄存器
        std::string ret_reg = load_to_reg(ret.value); 
        asm_out += "  mv a0, " + ret_reg + "\n";
    }
    // 恢复栈帧并返回
    asm_out += "  lw ra, " + std::to_string(current_frame_size - 4) + "(sp)\n";
    asm_out += "  li t0, 2048\n";
    asm_out += "  add sp, sp, t0\n";
    asm_out += "  ret\n";
}

void Visit(const koopa_raw_basic_block_t &bb) {
    if (bb->name && std::string(bb->name) != "%entry") {
        asm_out += clean_label(bb->name) + ":\n";
    }
    for (size_t i = 0; i < bb->insts.len; ++i) {
        koopa_raw_value_t inst = (koopa_raw_value_t) bb->insts.buffer[i];
        
        // 跳转前刷栈保护（极其关键）
        if (inst->kind.tag == KOOPA_RVT_BRANCH || inst->kind.tag == KOOPA_RVT_JUMP) {
            for (auto& pair : var_to_reg) {
                if (!pair.second.empty() && !isdigit(pair.second[0]) && pair.second[0] != '-') {
                    int safe_offset = get_stack_offset(pair.first);
                    asm_out += "  sw " + pair.second + ", " + std::to_string(safe_offset) + "(sp)\n";
                    pair.second = std::to_string(safe_offset);
                }
            }
        }

        if (inst->kind.tag == KOOPA_RVT_RETURN) {
            Visit(inst->kind.data.ret);
        } else if (inst->kind.tag == KOOPA_RVT_BRANCH) {
            std::string cond_reg = load_to_reg(inst->kind.data.branch.cond); 
            std::string true_bb = clean_label(inst->kind.data.branch.true_bb->name);
            std::string false_bb = clean_label(inst->kind.data.branch.false_bb->name);
            asm_out += "  bnez " + cond_reg + ", " + true_bb + "\n";
            asm_out += "  j " + false_bb + "\n";
            reg_top = 0;
        } else if (inst->kind.tag == KOOPA_RVT_JUMP) {
            std::string target_bb = clean_label(inst->kind.data.jump.target->name);
            asm_out += "  j " + target_bb + "\n";
            reg_top = 0;
        } else {
            ProcessInstruction(inst);
        }
    }
}


void Visit(const koopa_raw_function_t &func) {
    if (func->bbs.len == 0) return;
    std::string name = clean_label(func->name);
    asm_out += "  .globl " + name + "\n" + name + ":\n";
    
    current_stack_offset = 128;
    stack_map.clear();
    reg_top = 0; 
    var_to_reg.clear(); 

    // 简单粗暴但有效：分配 2048 字节的栈帧，防止深层递归或大量变量爆栈
        current_frame_size = 2048; 
    asm_out += "  li t0, 2048\n";
    asm_out += "  sub sp, sp, t0\n";
    asm_out += "  sw ra, " + std::to_string(current_frame_size - 4) + "(sp)\n"; 

    // 【关键】保存形参：函数调用者把参数放在 a0-a7，我们要存到栈上
        for (size_t i = 0; i < func->params.len; ++i) {
        koopa_raw_value_t param = (koopa_raw_value_t)func->params.buffer[i];
        std::string p_name = get_val_name(param);
        int offset = get_stack_offset(p_name); // 分配局部变量位置
        
        if (i < 8) {
            asm_out += "  sw a" + std::to_string(i) + ", " + std::to_string(offset) + "(sp)\n";
        } else {
            // 第 9 个及以后的参数，从调用者的栈帧里读
            // 进入本函数时 sp 减去了 512，所以要加回来
                        // 第 9 个及以后的参数，从调用者的栈帧里读
            int caller_offset = current_frame_size + (i - 8) * 4;
            asm_out += "  li t0, " + std::to_string(caller_offset) + "\n";
            asm_out += "  add t0, sp, t0\n";
            asm_out += "  lw t0, 0(t0)\n";
            asm_out += "  sw t0, " + std::to_string(offset) + "(sp)\n";
        }
        var_to_reg[p_name] = std::to_string(offset); 
    }
    
    for (size_t j = 0; j < func->bbs.len; ++j) {
        koopa_raw_basic_block_t bb = (koopa_raw_basic_block_t) func->bbs.buffer[j];
        Visit(bb);
    }
    
}

void Visit(const koopa_raw_program_t &program) {
    // 1. 生成全局变量（放在 .data 段）
    if (program.values.len > 0) {
        asm_out += "  .data\n";
        for (size_t i = 0; i < program.values.len; ++i) {
            koopa_raw_value_t val = (koopa_raw_value_t)program.values.buffer[i];
            if (val->kind.tag == KOOPA_RVT_GLOBAL_ALLOC) {
                std::string name = clean_label(val->name);
                asm_out += "  .globl " + name + "\n";
                asm_out += name + ":\n";
                int init_val = 0;
                if (val->kind.data.global_alloc.init->kind.tag == KOOPA_RVT_INTEGER) {
                    init_val = val->kind.data.global_alloc.init->kind.data.integer.value;
                }
                asm_out += "  .word " + std::to_string(init_val) + "\n";
            }
        }
    }

    // 2. 生成函数（放在 .text 段）
    asm_out += "  .text\n";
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
        std::cerr << "=== KOOPA PARSE ERROR ===" << std::endl;
        std::cerr << koopa_ir << std::endl;
        std::cerr << "=========================" << std::endl;
        return "";
    }
    koopa_raw_program_builder_t builder = koopa_new_raw_program_builder();
    koopa_raw_program_t raw = koopa_build_raw_program(builder, program);
    koopa_delete_program(program);

    Visit(raw);

    koopa_delete_raw_program_builder(builder);
    return asm_out;
}