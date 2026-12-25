#include "koopa_generator.h"
#include "koopa.h"
#include <iostream>
#include <string>
#include <cstdlib>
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
int size_of(koopa_raw_type_t t) {
    if (!t) return 4;
    switch (t->tag) {
        case KOOPA_RTT_INT32:   return 4;
        case KOOPA_RTT_POINTER: return 4;
        case KOOPA_RTT_ARRAY:   return (int)t->data.array.len * size_of(t->data.array.base);
        default: return 4;
    }
}

int align4(int x) { return (x + 3) & ~3; }
static int reg_top = 0; 
static std::unordered_map<std::string, std::string> var_to_reg;
static std::unordered_map<std::string, int> stack_map;
static int current_stack_offset = 0;
static int current_frame_size = 0; // 用于在 return 时恢复栈帧

// 栈偏移可能大于 2047（大数组/大栈帧），统一走这两个函数
void store_sp(const std::string& reg, int off);
void load_sp(const std::string& reg, int off);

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
            load_sp(reg, std::atoi(loc.c_str()));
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
int get_stack_offset(const std::string& name, int size = 4) {
    auto it = stack_map.find(name);
    if (it != stack_map.end()) return it->second;
    current_stack_offset = align4(current_stack_offset);
    int offset = current_stack_offset;
    stack_map[name] = offset;
    current_stack_offset += align4(size);
    return offset;
}

void store_sp(const std::string& reg, int off) {
    if (off >= -2048 && off <= 2047) {
        asm_out += "  sw " + reg + ", " + std::to_string(off) + "(sp)\n";
    } else {
        std::string tmp = (reg == "t0") ? "t1" : "t0";
        asm_out += "  li " + tmp + ", " + std::to_string(off) + "\n";
        asm_out += "  add " + tmp + ", sp, " + tmp + "\n";
        asm_out += "  sw " + reg + ", 0(" + tmp + ")\n";
    }
}

void load_sp(const std::string& reg, int off) {
    if (off >= -2048 && off <= 2047) {
        asm_out += "  lw " + reg + ", " + std::to_string(off) + "(sp)\n";
    } else {
        std::string tmp = (reg == "t0") ? "t1" : "t0";
        asm_out += "  li " + tmp + ", " + std::to_string(off) + "\n";
        asm_out += "  add " + tmp + ", sp, " + tmp + "\n";
        asm_out += "  lw " + reg + ", 0(" + tmp + ")\n";
    }
}



void spill_regs_to_stack() {
    for (auto& pair : var_to_reg) {
        const std::string& loc = pair.second;
        if (!loc.empty() && !isdigit(static_cast<unsigned char>(loc[0])) && loc[0] != '-') {
            int offset = get_stack_offset(pair.first);
            store_sp(loc, offset);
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

std::string addr_of(koopa_raw_value_t v) {
    if (v->kind.tag == KOOPA_RVT_ALLOC) {
        int off = get_stack_offset(get_val_name(v), 4);
        std::string r = alloc_reg();
        if (off >= -2048 && off <= 2047) {
            asm_out += "  addi " + r + ", sp, " + std::to_string(off) + "\n";
        } else {
            asm_out += "  li " + r + ", " + std::to_string(off) + "\n";
            asm_out += "  add " + r + ", sp, " + r + "\n";
        }
        return r;
    }
    if (v->kind.tag == KOOPA_RVT_GLOBAL_ALLOC) {
        std::string r = alloc_reg();
        asm_out += "  la " + r + ", " + clean_label(get_val_name(v)) + "\n";
        return r;
    }
    return load_to_reg(v);
}

std::string Visit(const koopa_raw_value_t &value) {
    std::string name = get_val_name(value);
    if (var_to_reg.count(name)) {
        std::string loc = var_to_reg[name];
        if (isdigit(loc[0]) || loc[0] == '-') {
            std::string reg = alloc_reg();
            load_sp(reg, std::atoi(loc.c_str()));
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
                store_sp(arg_reg, arg_off); 
                arg_offsets.push_back(arg_off);
            }
            
            for (size_t i = 0; i < call.args.len && i < 8; ++i) {
                load_sp("a" + std::to_string(i), arg_offsets[i]);
            }
            for (size_t i = 8; i < call.args.len; ++i) {
                load_sp("t0", arg_offsets[i]);
                asm_out += "  sw t0, " + std::to_string((i - 8) * 4) + "(sp)\n"; 
            }
            
            asm_out += "  call " + func_name + "\n";
            reg_top = 0; 
            return "a0"; 
        }
        case KOOPA_RVT_GLOBAL_ALLOC: {
            std::string reg = alloc_reg();
            asm_out += "  la " + reg + ", " + clean_label(name) + "\n";
            return reg;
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
    store_sp(lhs_reg, lhs_off);
    
    // 2. 算右边
    std::string rhs_reg = Visit(binary.rhs);
    store_sp(rhs_reg, rhs_off);
    
    // 3. 从各自独立的位置加载
    std::string safe_lhs = alloc_reg();
    std::string safe_rhs = alloc_reg();
    load_sp(safe_lhs, lhs_off);
    load_sp(safe_rhs, rhs_off);
    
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
        int off = get_stack_offset(name);
        store_sp(res_reg, off);
        var_to_reg[name] = std::to_string(off);
    } else if (inst->kind.tag == KOOPA_RVT_ALLOC) {
        int sz = size_of(inst->ty->data.pointer.base);
        int offset = get_stack_offset(name, sz);
        var_to_reg[name] = std::to_string(offset);
    } else if (inst->kind.tag == KOOPA_RVT_STORE) {
        std::string val_reg = load_to_reg(inst->kind.data.store.value);
        koopa_raw_value_t dest = inst->kind.data.store.dest;
        asm_out += "  mv s4, " + val_reg + "\n";  // s4 不在寄存器池里，不会被后续分配覆盖
        if (dest->kind.tag == KOOPA_RVT_ALLOC) {
            int off = get_stack_offset(get_val_name(dest), 4);
            store_sp("s4", off);
        } else if (dest->kind.tag == KOOPA_RVT_GLOBAL_ALLOC) {
            std::string addr = alloc_reg();
            asm_out += "  la " + addr + ", " + clean_label(get_val_name(dest)) + "\n";
            asm_out += "  sw s4, 0(" + addr + ")\n";
        } else {
            std::string addr = load_to_reg(dest);
            asm_out += "  sw s4, 0(" + addr + ")\n";
        }
    } else if (inst->kind.tag == KOOPA_RVT_LOAD) {
        koopa_raw_value_t src = inst->kind.data.load.src;
        std::string reg = alloc_reg();
        if (src->kind.tag == KOOPA_RVT_ALLOC) {
            int off = get_stack_offset(get_val_name(src), 4);
            load_sp(reg, off);
        } else if (src->kind.tag == KOOPA_RVT_GLOBAL_ALLOC) {
            asm_out += "  la " + reg + ", " + clean_label(get_val_name(src)) + "\n";
            asm_out += "  lw " + reg + ", 0(" + reg + ")\n";
        } else {
            std::string addr = load_to_reg(src);
            asm_out += "  lw " + reg + ", 0(" + addr + ")\n";
        }
        int off = get_stack_offset(name);
        store_sp(reg, off);
        var_to_reg[name] = std::to_string(off);
        } else if (inst->kind.tag == KOOPA_RVT_GET_ELEM_PTR || inst->kind.tag == KOOPA_RVT_GET_PTR) {
        koopa_raw_value_t src = (inst->kind.tag == KOOPA_RVT_GET_ELEM_PTR) ? inst->kind.data.get_elem_ptr.src : inst->kind.data.get_ptr.src;
        koopa_raw_value_t index = (inst->kind.tag == KOOPA_RVT_GET_ELEM_PTR) ? inst->kind.data.get_elem_ptr.index : inst->kind.data.get_ptr.index;

        std::string base = addr_of(src);
        asm_out += "  mv s5, " + base + "\n";
        std::string idx = load_to_reg(index);
        asm_out += "  mv s6, " + idx + "\n";

        koopa_raw_type_t t = src->ty->data.pointer.base;
        int stride = (inst->kind.tag == KOOPA_RVT_GET_ELEM_PTR) ? size_of(t->data.array.base) : size_of(t);

        // s5/s6 不会被 alloc_reg 复用，所以基址和下标一定安全
        asm_out += "  li s7, " + std::to_string(stride) + "\n";
        asm_out += "  mul s7, s6, s7\n";
        asm_out += "  add s7, s5, s7\n";
        int off = get_stack_offset(name);
        store_sp("s7", off);
        var_to_reg[name] = std::to_string(off);
    } else if (inst->kind.tag == KOOPA_RVT_CALL) {
        std::string res_reg = Visit(inst);
        int offset = get_stack_offset(name); 
        store_sp(res_reg, offset);
        var_to_reg[name] = std::to_string(offset);
    }
}

void Visit(const koopa_raw_return_t &ret) {
    if (ret.value) {
        std::string ret_reg = load_to_reg(ret.value);
        asm_out += "  mv a0, " + ret_reg + "\n";
    }
    load_sp("ra", current_frame_size - 4);
    asm_out += "  li t0, " + std::to_string(current_frame_size) + "\n";
    asm_out += "  add sp, sp, t0\n";
    asm_out += "  ret\n";
}

void prepare_frame(koopa_raw_function_t func) {
    current_stack_offset = 128;
    stack_map.clear();
    for (size_t j = 0; j < func->bbs.len; ++j) {
        auto bb = (koopa_raw_basic_block_t)func->bbs.buffer[j];
        for (size_t i = 0; i < bb->insts.len; ++i) {
            auto inst = (koopa_raw_value_t)bb->insts.buffer[i];
            if (inst->kind.tag == KOOPA_RVT_ALLOC) {
                int sz = size_of(inst->ty->data.pointer.base);
                get_stack_offset(get_val_name(inst), sz);
            }
        }
    }
    for (size_t i = 0; i < func->params.len; ++i) {
        auto p = (koopa_raw_value_t)func->params.buffer[i];
        get_stack_offset(get_val_name(p), 4);
    }
    // 帧大小要等整个函数生成完才知道，见 Visit(function) 的两遍处理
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
                    store_sp(pair.second, safe_offset);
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

    // 第一遍：只为确定栈帧大小（生成的内容丢弃）
    reg_top = 0;
    var_to_reg.clear();
    prepare_frame(func);
    std::string saved = asm_out;
    asm_out.clear();
    for (size_t j = 0; j < func->bbs.len; ++j) {
        koopa_raw_basic_block_t bb = (koopa_raw_basic_block_t) func->bbs.buffer[j];
        Visit(bb);
    }
    int frame = ((current_stack_offset + 16) + 15) / 16 * 16;
    asm_out = saved;

    // 第二遍：正式生成（偏移量分配顺序与第一遍一致，结果相同）
    reg_top = 0;
    var_to_reg.clear();
    prepare_frame(func);
    current_frame_size = frame;

    asm_out += "  .globl " + name + "\n" + name + ":\n";
    asm_out += "  li t0, " + std::to_string(frame) + "\n";
    asm_out += "  sub sp, sp, t0\n";
    store_sp("ra", frame - 4);

    for (size_t i = 0; i < func->params.len; ++i) {
        koopa_raw_value_t param = (koopa_raw_value_t)func->params.buffer[i];
        std::string p_name = get_val_name(param);
        int offset = get_stack_offset(p_name, 4);
        if (i < 8) {
            store_sp("a" + std::to_string(i), offset);
        } else {
            int caller_offset = frame + (int)((i - 8) * 4);
            asm_out += "  li t0, " + std::to_string(caller_offset) + "\n";
            asm_out += "  add t0, sp, t0\n";
            asm_out += "  lw t0, 0(t0)\n";
            store_sp("t0", offset);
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
                asm_out += "  .align 2\n";
                asm_out += name + ":\n";
                
                auto print_init = [&](auto&& self, koopa_raw_value_t init) -> void {
                    if (init->kind.tag == KOOPA_RVT_INTEGER) {
                        asm_out += "  .word " + std::to_string(init->kind.data.integer.value) + "\n";
                    } else if (init->kind.tag == KOOPA_RVT_ZERO_INIT) {
                        // 计算总大小
                        int total_size = 1;
                        koopa_raw_type_t ty = val->ty;
                        if (ty->tag == KOOPA_RTT_POINTER) ty = ty->data.pointer.base;
                        while (ty->tag == KOOPA_RTT_ARRAY) {
                            total_size *= ty->data.array.len;
                            ty = ty->data.array.base;
                        }
                        asm_out += "  .zero " + std::to_string(total_size * 4) + "\n";
                    } else if (init->kind.tag == KOOPA_RVT_AGGREGATE) {
                        for (size_t i = 0; i < init->kind.data.aggregate.elems.len; ++i) {
                            koopa_raw_value_t elem = (koopa_raw_value_t)init->kind.data.aggregate.elems.buffer[i];
                            self(self, elem);
                        }
                    }
                };
                print_init(print_init, val->kind.data.global_alloc.init);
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