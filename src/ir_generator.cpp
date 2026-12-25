#include "ir_generator.h"
#include <iostream>
#include <string>
#include <vector>
#include <unordered_map>
#include <utility>
#include <functional>

static int temp_counter = 0;
static int block_counter = 0;
static int var_counter = 0;
static bool is_global_scope = false; 
// 专门用来存全局变量
static std::unordered_map<std::string, std::string> global_vars;
// 1. 变量信息表（记录每个变量的类型和基地址）
struct VarInfo {
    std::string base;          
    std::vector<int> dims;     
    bool is_param = false;     
};
static std::vector<std::unordered_map<std::string, VarInfo>> var_info_stack;
static std::unordered_map<std::string, VarInfo> global_info;
static std::unordered_map<std::string, bool> func_is_void; 

// 2. 查找变量的工具函数
bool lookup_var(const std::string& name, VarInfo& out) {
    for (auto it = var_info_stack.rbegin(); it != var_info_stack.rend(); ++it) {
        auto f = it->find(name);
        if (f != it->end()) { out = f->second; return true; }
    }
    auto g = global_info.find(name);
    if (g != global_info.end()) { out = g->second; return true; }
    return false;
}

// 3. 构建数组形参类型（去掉第一维）
std::string build_param_type(const std::vector<int>& dims) {
    std::string ty = "i32";
    for (int i = (int)dims.size() - 1; i >= 1; --i) {
        ty = "[" + ty + ", " + std::to_string(dims[i]) + "]";
    }
    return "*" + ty;
}

// 4. 局部数组按线性下标生成地址
std::string emit_linear_ptr(const std::string& base, const std::vector<int>& dims, int linear, std::string& code) {
    std::string ptr = base;
    int idx = linear;
    for (size_t d = 0; d < dims.size(); ++d) {
        int stride = 1;
        for (size_t k = d + 1; k < dims.size(); ++k) stride *= dims[k];
        int di = stride ? idx / stride : 0;
        idx = stride ? idx % stride : 0;
        std::string next = "%" + std::to_string(temp_counter++);
        code += "  " + next + " = getelemptr " + ptr + ", " + std::to_string(di) + "\n";
        ptr = next;
    }
    return ptr;
}
static std::unordered_map<std::string, int> const_global_values; // 存全局常量的值

// 作用域栈
static std::vector<std::unordered_map<std::string, std::string>> scope_stack;
//循环栈
static std::vector<std::pair<std::string, std::string>> loop_stack;
// 根据维度列表生成 Koopa 类型，如 {3, 4} -> "[[i32, 4], 3]"
std::string build_array_type(const std::vector<int>& dims) {
    std::string ty = "i32";
    for (int i = (int)dims.size() - 1; i >= 0; --i) {
        int len = dims[i] == 0 ? 1 : dims[i];
        ty = "[" + ty + ", " + std::to_string(len) + "]";
    }
    return ty;
}

// 计算数组总元素个数
int calc_total_size(const std::vector<int>& dims) {
    int total = 1;
    for (int d : dims) total *= d;
    return total;
}

// ================= Lv9: 数组初始化列表 / 常量 =================

// 作用域常量表：支持 const int N = 3; int a[N];
static std::vector<std::unordered_map<std::string, int>> const_stack;

// 统计初始化列表里的标量叶子个数
static int count_leaves(InitListAST* list) {
    if (!list) return 0;
    int n = 0;
    for (size_t i = 0; i < list->elements.size(); ++i) {
        BaseAST* e = list->elements[i];
        if (!e) continue;
        if (e->kind == ASTKind::INIT_LIST) n += count_leaves(static_cast<InitListAST*>(e));
        else ++n;
    }
    return n;
}

// 推断 [] 的第一维长度
static int infer_first_dim(InitListAST* list, const std::vector<int>& dims) {
    if (!list || list->elements.empty()) return 0;
    if (list->elements[0] && list->elements[0]->kind == ASTKind::INIT_LIST) {
        return (int)list->elements.size();
    }
    int rest = 1;
    for (size_t i = 1; i < dims.size(); ++i) rest *= (dims[i] == 0 ? 1 : dims[i]);
    int leaves = count_leaves(list);
    return (leaves + rest - 1) / rest;
}

// 按 C 的行主序规则把初始化列表填进扁平槽位；slots[i]==nullptr 表示缺省（补 0）
static void fill_slots(const std::vector<int>& dims, InitListAST* list,
                       size_t& idx, int level, size_t& pos,
                       std::vector<BaseAST*>& slots) {
    int n = dims[level];
    for (int k = 0; k < n; ++k) {
        bool has = (idx < list->elements.size() && list->elements[idx]);
        if (has && list->elements[idx]->kind == ASTKind::INIT_LIST) {
            InitListAST* sub = static_cast<InitListAST*>(list->elements[idx]);
            if (level + 1 == (int)dims.size()) {
                if (!sub->elements.empty() && sub->elements[0] &&
                    sub->elements[0]->kind != ASTKind::INIT_LIST) {
                    slots[pos] = sub->elements[0];
                }
                ++pos;
            } else {
                size_t sub_idx = 0;
                fill_slots(dims, sub, sub_idx, level + 1, pos, slots);
            }
            ++idx;
        } else if (level + 1 == (int)dims.size()) {
            if (has) slots[pos] = list->elements[idx++];
            ++pos;
        } else {
            // 花括号省略：用同一个列表继续往下填满这个子数组
            fill_slots(dims, list, idx, level + 1, pos, slots);
        }
    }
}

// 由扁平值生成全局初始化用的嵌套 {…}
static std::string build_init_text(const std::vector<int>& dims,const std::vector<int>& vals,size_t& pos, int level) {
    std::string s = "{";
    bool last = (level + 1 == (int)dims.size());
    for (int i = 0; i < dims[level]; ++i) {
        if (i > 0) s += ", ";
        if (last) s += std::to_string(vals[pos++]);
        else s += build_init_text(dims, vals, pos, level + 1);
    }
    s += "}";
    return s;
}
struct Result {
    std::string code;
    std::string operand;
    bool terminated = false;  // 是否以控制流终止指令(ret/br/jump)结尾
};

// 生成新的基本块标号
std::string new_label() {
    return "%L" + std::to_string(block_counter++);
}

Result visit(BaseAST* node);
Result visit(CompUnitAST* node);
Result visit(FuncDefAST* node);
Result visit(BlockAST* node);
Result visit(ReturnAST* node);
Result visit(VarDefAST* node);
Result visit(AssignAST* node);
Result visit(NumberAST* node);
Result visit(VarRefAST* node);
Result visit(BinaryExpAST* node);
Result visit(UnaryExpAST* node);
Result visit(ExpStmtAST* node);
Result visit(IfStmtAST* node);
Result visit(WhileStmtAST* node);
Result visit(BreakAST* node);
Result visit(ContinueAST* node);
Result visit(CallAST* node);
Result visit(FuncParamAST* node);
Result visit(ArrayRefAST* node);

// 数组寻址辅助函数（用于 CallAST 传递数组参数）
std::string emit_array_addr(ArrayRefAST* ref, const VarInfo& info, bool decay, std::string& code) {
    std::string ptr = info.base;
    for (size_t i = 0; i < ref->indices.size(); ++i) {
        Result idx = visit(ref->indices[i]);
        code += idx.code;
        std::string idx_op = idx.operand.empty() ? "0" : idx.operand;
        
        bool first_param = info.is_param && (i == 0);
        std::string next = "%" + std::to_string(temp_counter++);
        code += "  " + next + " = " + (first_param ? "getptr " : "getelemptr ") + ptr + ", " + idx_op + "\n";
        ptr = next;
    }
    if (decay) {
        std::string next = "%" + std::to_string(temp_counter++);
        code += "  " + next + " = getelemptr " + ptr + ", 0\n";
        ptr = next;
    }
    return ptr;
}
// 专门用来在编译期计算常量表达式
int eval_const(BaseAST* node) {
    if (!node) return 0;
    if (node->kind == ASTKind::NUMBER) return static_cast<NumberAST*>(node)->val;
        if (node->kind == ASTKind::VAR_REF) {
        std::string name = static_cast<VarRefAST*>(node)->name;
        for (auto it = const_stack.rbegin(); it != const_stack.rend(); ++it) {
            auto f = it->find(name);
            if (f != it->end()) return f->second;
        }
        auto g = const_global_values.find(name);
        if (g != const_global_values.end()) return g->second;
        return 0;
    }
    if (node->kind == ASTKind::UNARY) {
        auto* un = static_cast<UnaryExpAST*>(node);
        int v = eval_const(un->operand);
        if (un->op == '-') return -v;
        if (un->op == '!') return v == 0 ? 1 : 0;
        return v;
    }
    if (node->kind == ASTKind::BINARY) {
        auto* bin = static_cast<BinaryExpAST*>(node);
        int l = eval_const(bin->lhs);
        int r = eval_const(bin->rhs);
        switch (bin->op) {
            case '+': return l + r;
            case '-': return l - r;
            case '*': return l * r;
            case '/': return r != 0 ? l / r : 0;
            case '%': return r != 0 ? l % r : 0;
            case '<': return l < r;
            case '>': return l > r;
            case 'L': return l <= r;
            case 'G': return l >= r;
            case 'E': return l == r;
            case 'N': return l != r;
            case 'A': return l && r;
            case 'O': return l || r;
        }
    }
    return 0; // 兜底
}

Result visit(CompUnitAST* node) {
    if (!node) return {"", ""};
    std::string code = "";
    func_is_void.clear();
    func_is_void["putint"] = true;
    func_is_void["putch"] = true;
    func_is_void["putarray"] = true;
    func_is_void["starttime"] = true;
    func_is_void["stoptime"] = true;

    for (auto* item : node->items) {
        if (item->kind == ASTKind::FUNC_DEF) {
            auto* f = static_cast<FuncDefAST*>(item);
            func_is_void[f->func_name] = f->is_void;
        }
    }

    code += "decl @getint(): i32\n";
    code += "decl @getch(): i32\n";
    code += "decl @getarray(*i32): i32\n";
    code += "decl @putint(i32)\n";
    code += "decl @putch(i32)\n";
    code += "decl @putarray(i32, *i32)\n";
    code += "decl @starttime()\n";
    code += "decl @stoptime()\n";

    for (auto* item : node->items) {
        is_global_scope = (item->kind != ASTKind::FUNC_DEF);
        Result res = visit(item);
        code += res.code;
    }
    is_global_scope = false;
    return {code, ""};
}

Result visit(FuncDefAST* node) {
    if (!node) return {"", ""};
    scope_stack.clear();
    scope_stack.push_back({});
    var_info_stack.clear();
    var_info_stack.push_back({});
    const_stack.clear();
    const_stack.push_back({});

    std::string params_str = "";
    std::string entry_code = "";

    for (size_t i = 0; i < node->params.size(); ++i) {
        auto* param = static_cast<FuncParamAST*>(node->params[i]);
        if (i > 0) params_str += ", ";
         // 形参可能和全局变量同名（如全局 int n 和函数形参 int n）。
        // libkoopa 解析 @ 符号时优先查全局表，同名会让形参被当成全局指针，
        // 所以这里给 IR 里的形参统一加前缀，保证 @ 符号唯一。
        std::string p_sym = "@arg" + std::to_string(i) + "_" + param->name;
        VarInfo info;
                if (!param->dims.empty()) {
            std::vector<int> param_dims;
            for (auto* d : param->dims) {
                auto* dim = static_cast<ArrayDimAST*>(d);
                param_dims.push_back(eval_const(dim->length));
            }
            params_str += p_sym + ": " + build_param_type(param_dims);
            info.base = p_sym;
            info.dims = param_dims; // 赋值 vector<int>
            info.is_param = true;
        } else {
            params_str += p_sym + ": i32";
            std::string alloc_name = "%" + param->name + "_" + std::to_string(var_counter++);
            entry_code += "  " + alloc_name + " = alloc i32\n";
            entry_code += "  store " + p_sym + ", " + alloc_name + "\n";
            info.base = alloc_name;
            info.is_param = false;
        }
        scope_stack.back()[param->name] = info.base;
        var_info_stack.back()[param->name] = info;
    }

    Result body = visit(node->body);
    std::string code = "fun @" + node->func_name + "(" + params_str + ")";
    if (!node->is_void) code += ": i32"; 
    code += " {\n%entry:\n";
    code += entry_code;
    code += body.code;

    if (!body.terminated) {
        code += node->is_void ? "  ret\n" : "  ret 0\n";
    }
    code += "}\n";
    return {code, ""};
}

Result visit(BlockAST* node) {
    if (!node) return {"", ""};
    if (node->is_scope) {
        scope_stack.push_back({});
        var_info_stack.push_back({});
        const_stack.push_back({});          // ← 新增
    }
    std::string code = "";
    bool terminated = false;
    for (auto stmt : node->stmts) {
        if (stmt && !terminated) {
            Result res = visit(stmt);
            code += res.code;
            terminated = res.terminated;
        }
    }
    if (node->is_scope) {
        scope_stack.pop_back();
        var_info_stack.pop_back();
        const_stack.pop_back();             // ← 新增
    }
    return {code, "", terminated};
}


Result visit(VarDefAST* node) {
    if (!node || node->name.empty()) return {"", ""};

    // 1. 解析维度（数组长度必须是常量表达式）
    std::vector<int> dims;
    for (size_t i = 0; i < node->dims.size(); ++i) {
        ArrayDimAST* dim = static_cast<ArrayDimAST*>(node->dims[i]);
        dims.push_back(eval_const(dim->length));
    }
    bool is_array = !dims.empty();

    // 2. [] 的第一维按初始化列表推断
    if (is_array && dims[0] == 0 && node->init_val &&
        node->init_val->kind == ASTKind::INIT_LIST) {
        dims[0] = infer_first_dim(static_cast<InitListAST*>(node->init_val), dims);
    }

    // 3. 全局变量 / 全局常量
    if (is_global_scope) {
        std::string ty_str = build_array_type(dims);
        std::string code = "global @" + node->name + " = alloc " + ty_str;
        if (node->init_val) {
            if (is_array && node->init_val->kind == ASTKind::INIT_LIST) {
                int total = calc_total_size(dims);
                std::vector<BaseAST*> slots(total, (BaseAST*)nullptr);
                size_t idx = 0, pos = 0;
                fill_slots(dims, static_cast<InitListAST*>(node->init_val),
                           idx, 0, pos, slots);
                std::vector<int> vals(total, 0);
                for (int i = 0; i < total; ++i)
                    if (slots[i]) vals[i] = eval_const(slots[i]);
                size_t p = 0;
                code += ", " + build_init_text(dims, vals, p, 0);
            } else {
                int val = eval_const(node->init_val);
                code += ", " + std::to_string(val);
                if (!is_array) const_global_values[node->name] = val;
            }
        } else {
            code += ", zeroinit";
        }
        code += "\n";
        global_vars[node->name] = "@" + node->name;
        VarInfo gi;
        gi.base = "@" + node->name;
        gi.dims = dims;
        gi.is_param = false;
        global_info[node->name] = gi;
        return {code, ""};
    }

    // 4. 局部变量
    std::string alloc_name = "%" + node->name + "_" + std::to_string(var_counter++);
    std::string ty_str = build_array_type(dims);
    std::string code = "  " + alloc_name + " = alloc " + ty_str + "\n";

    if (node->init_val) {
        if (!is_array) {
            Result val = visit(node->init_val);
            code += val.code;
            code += "  store " + (val.operand.empty() ? "0" : val.operand) + ", " + alloc_name + "\n";
        } else if (node->init_val->kind == ASTKind::INIT_LIST) {
            int total = calc_total_size(dims);
            std::vector<BaseAST*> slots(total, (BaseAST*)nullptr);
            size_t idx = 0, pos = 0;
            fill_slots(dims, static_cast<InitListAST*>(node->init_val),
                       idx, 0, pos, slots);
            for (int i = 0; i < total; ++i) {
                std::string ptr = emit_linear_ptr(alloc_name, dims, i, code);
                if (slots[i]) {
                    Result val = visit(slots[i]);
                    code += val.code;
                    code += "  store " + (val.operand.empty() ? "0" : val.operand) + ", " + ptr + "\n";
                } else {
                    code += "  store 0, " + ptr + "\n";
                }
            }
        } else {
            // 形如 int a[1] = 5（合法 SysY 程序里基本不会出现）
            Result val = visit(node->init_val);
            code += val.code;
            std::string ptr = "%" + std::to_string(temp_counter++);
            code += "  " + ptr + " = getelemptr " + alloc_name + ", 0\n";
            code += "  store " + (val.operand.empty() ? "0" : val.operand) + ", " + ptr + "\n";
        }
    }

    scope_stack.back()[node->name] = alloc_name;
    VarInfo li;
    li.base = alloc_name;
    li.dims = dims;
    li.is_param = false;
    var_info_stack.back()[node->name] = li;

    // 5. 局部 const 记入常量表，供数组长度等常量表达式使用
    if (node->is_const && !is_array) {
        const_stack.back()[node->name] = eval_const(node->init_val);
    }
    return {code, ""};
}

Result visit(CallAST* node) {
    if (!node) return {"", "0"};
    std::string code = "";
    std::string args_str = "";

    for (size_t i = 0; i < node->args.size(); ++i) {
        auto* arg = node->args[i];
        std::string arg_op;
        if (arg->kind == ASTKind::VAR_REF) {
            std::string name = static_cast<VarRefAST*>(arg)->name;
            VarInfo info;
            if (lookup_var(name, info) && !info.dims.empty()) {
                if (info.is_param) {
                    arg_op = info.base;
                } else {
                    std::string tmp = "%" + std::to_string(temp_counter++);
                    code += "  " + tmp + " = getelemptr " + info.base + ", 0\n";
                    arg_op = tmp;
                }
            } else {
                Result r = visit(arg);
                code += r.code;
                arg_op = r.operand.empty() ? "0" : r.operand;
            }
        } else if (arg->kind == ASTKind::ARRAY_REF) {
            auto* ref = static_cast<ArrayRefAST*>(arg);
            VarInfo info;
            bool found = lookup_var(ref->name, info);
            int rank = found ? (int)info.dims.size() : (int)ref->indices.size();
            if ((int)ref->indices.size() < rank) {
                arg_op = emit_array_addr(ref, info, true, code);
            } else {
                Result r = visit(arg);
                code += r.code;
                arg_op = r.operand.empty() ? "0" : r.operand;
            }
        } else {
            Result r = visit(arg);
            code += r.code;
            arg_op = r.operand.empty() ? "0" : r.operand;
        }
        if (i > 0) args_str += ", ";
        args_str += arg_op;
    }

    bool is_void = func_is_void.count(node->func_name) && func_is_void[node->func_name];
    if (is_void) {
        code += "  call @" + node->func_name + "(" + args_str + ")\n";
        return {code, ""};
    } else {
        std::string temp = "%" + std::to_string(temp_counter++);
        code += "  " + temp + " = call @" + node->func_name + "(" + args_str + ")\n";
        return {code, temp};
    }
}

Result visit(FuncParamAST* node) {
    if (!node) return {"", ""};
    return {"", ""}; // 在通用遍历中直接返回空，因为参数是在 FuncDef 里特判处理的
}

Result visit(AssignAST* node) {
    if (!node || node->name.empty()) return {"", ""};
    Result val = visit(node->val);
    std::string code = val.code;
    std::string op = val.operand.empty() ? "0" : val.operand;

    VarInfo info;
    bool found = lookup_var(node->name, info);
    std::string base = found ? info.base : "";
    if (base.empty()) return {code, ""};

    if (!node->indices.empty()) {
        std::string ptr = base;
        for (size_t i = 0; i < node->indices.size(); ++i) {
            Result idx = visit(node->indices[i]);
            code += idx.code;
            std::string idx_op = idx.operand.empty() ? "0" : idx.operand;
            bool first_param = found && info.is_param && (i == 0);
            std::string next = "%" + std::to_string(temp_counter++);
            code += "  " + next + " = " + (first_param ? "getptr " : "getelemptr ") + ptr + ", " + idx_op + "\n";
            ptr = next;
        }
        code += "  store " + op + ", " + ptr + "\n";
    } else {
        code += "  store " + op + ", " + base + "\n";
    }
    return {code, ""};
}

Result visit(VarRefAST* node) {
    if (!node || node->name.empty()) return {"", "0"};
    std::string alloc_name = "";
    for (auto it = scope_stack.rbegin(); it != scope_stack.rend(); ++it) {
        if (it->count(node->name)) {
            alloc_name = it->at(node->name);
            break;
        }
    }
    if (alloc_name.empty() && global_vars.count(node->name)) {
        alloc_name = global_vars[node->name];
    }
    if (alloc_name.empty()) return {"", "0"};
    
    std::string temp = "%" + std::to_string(temp_counter++);
    return {"  " + temp + " = load " + alloc_name + "\n", temp};
}

// ================= Lv9.1: 数组下标访问 =================
Result visit(ArrayRefAST* node) {
    if (!node) return {"", "0"};
    VarInfo info;
    bool found = lookup_var(node->name, info);
    if (!found) return {"", "0"};
    std::string code = "";
    std::string ptr = info.base;
    for (size_t i = 0; i < node->indices.size(); ++i) {
        Result idx = visit(node->indices[i]);
        code += idx.code;
        std::string idx_op = idx.operand.empty() ? "0" : idx.operand;
        bool first_param = info.is_param && (i == 0);
        std::string next = "%" + std::to_string(temp_counter++);
        code += "  " + next + " = " + (first_param ? "getptr " : "getelemptr ") + ptr + ", " + idx_op + "\n";
        ptr = next;
    }
    std::string res = "%" + std::to_string(temp_counter++);
    code += "  " + res + " = load " + ptr + "\n";
    return {code, res};
}

Result visit(ReturnAST* node) {
    if (!node) return {"", ""};
    if (!node->exp) return {"  ret\n", "", true}; 
    Result exp = visit(node->exp);
    std::string code = exp.code + "  ret " + (exp.operand.empty() ? "0" : exp.operand) + "\n";
    return {code, "", true};
}

Result visit(NumberAST* node) {
    if (!node) return {"", "0"};
    return {"", std::to_string(node->val)};
}

Result visit(BinaryExpAST* node) {
    if (!node) return {"", "0"};
    
    // 逻辑与/或：短路求值（使用 alloc 变量，避开 phi 的 SSA 限制）
    if (node->op == 'A' || node->op == 'O') {
        Result lhs = visit(node->lhs);
        std::string lhs_op = lhs.operand.empty() ? "0" : lhs.operand;
        
        // 【核心修复】必须用 % 开头，它是局部变量！
        std::string result_var = "%sc_" + std::to_string(var_counter++);
        std::string rhs_label = new_label();
        std::string short_label = new_label();
        std::string end_label = new_label();
        
        std::string code = "  " + result_var + " = alloc i32\n";
        code += lhs.code;

        std::string lhs_bool = "%" + std::to_string(temp_counter++);
        code += "  " + lhs_bool + " = ne " + lhs_op + ", 0\n";

        // &&: lhs!=0 才算 rhs；||: lhs!=0 直接短路为 1
       if (node->op == 'A') {
            code += "  br " + lhs_bool + ", " + rhs_label + ", " + short_label + "\n";
        } else {
            code += "  br " + lhs_bool + ", " + short_label + ", " + rhs_label + "\n";
        }
        
        code += short_label + ":\n";
        code += "  store " + std::string(node->op == 'A' ? "0" : "1") + ", " + result_var + "\n";
        code += "  jump " + end_label + "\n";
        
        code += rhs_label + ":\n";
        Result rhs = visit(node->rhs);
        std::string rhs_op = rhs.operand.empty() ? "0" : rhs.operand;
        code += rhs.code;
        
        // 强制将右侧转为布尔值
        std::string rhs_bool = "%" + std::to_string(temp_counter++);
        code += "  " + rhs_bool + " = ne " + rhs_op + ", 0\n";
        code += "  store " + rhs_bool + ", " + result_var + "\n";
        code += "  jump " + end_label + "\n";
        
        code += end_label + ":\n";
        std::string res = "%" + std::to_string(temp_counter++);
        code += "  " + res + " = load " + result_var + "\n";
        return {code, res};
    }
    
    // 其余二元运算（算术/比较）
    Result lhs = visit(node->lhs);
    Result rhs = visit(node->rhs);
    std::string temp = "%" + std::to_string(temp_counter++);
    std::string op_str = "";
    std::string lhs_op = lhs.operand.empty() ? "0" : lhs.operand;
    std::string rhs_op = rhs.operand.empty() ? "0" : rhs.operand;

    if (node->op == 'N') {
        std::string eq_temp = "%" + std::to_string(temp_counter++);
        std::string code = lhs.code + rhs.code;
        code += "  " + eq_temp + " = eq " + lhs_op + ", " + rhs_op + "\n";
        code += "  " + temp + " = eq " + eq_temp + ", 0\n";
        return {code, temp};
    }

    switch (node->op) {
        case '+': op_str = "add"; break;
        case '-': op_str = "sub"; break;
        case '*': op_str = "mul"; break;
        case '/': op_str = "div"; break;
        case '%': op_str = "mod"; break;
        case '<': op_str = "lt"; break;
        case '>': op_str = "gt"; break;
        case 'L': op_str = "le"; break;
        case 'G': op_str = "ge"; break;
        case 'E': op_str = "eq"; break;
        default: break;
    }
    std::string code = lhs.code + rhs.code;
    code += "  " + temp + " = " + op_str + " " + lhs_op + ", " + rhs_op + "\n";
    return {code, temp};
}

Result visit(UnaryExpAST* node) {
    if (!node) return {"", "0"};
    Result operand = visit(node->operand);
    std::string op = operand.operand.empty() ? "0" : operand.operand;

    if (node->op == '-') {
        std::string temp = "%" + std::to_string(temp_counter++);
        std::string code = operand.code;
        code += "  " + temp + " = sub 0, " + op + "\n";
        return {code, temp};
    } else if (node->op == '!') {
        std::string temp = "%" + std::to_string(temp_counter++);
        std::string code = operand.code;
        code += "  " + temp + " = eq " + op + ", 0\n";
        return {code, temp};
    }
    return operand;
}

Result visit(ExpStmtAST* node) {
    if (!node) return {"", ""};
    Result res = visit(node->exp);
    return {res.code, ""};
}

Result visit(IfStmtAST* node) {
    if (!node) return {"", ""};
    
    Result cond = visit(node->cond);
    std::string cond_op = cond.operand.empty() ? "0" : cond.operand;
    
    std::string then_label = new_label();
    std::string end_label = new_label();
    std::string else_label = node->else_stmt ? new_label() : end_label;
    
    std::string code = cond.code;
    code += "  br " + cond_op + ", " + then_label + ", " + else_label + "\n";
    
    // then 分支
    code += then_label + ":\n";
    Result then_res = visit(node->then_stmt);
    code += then_res.code;
    bool then_terminated = then_res.terminated;
    if (!then_terminated) {
        code += "  jump " + end_label + "\n";
    }
    
    bool terminated = then_terminated;
    
    if (node->else_stmt) {
        code += else_label + ":\n";
        Result else_res = visit(node->else_stmt);
        code += else_res.code;
        if (!else_res.terminated) {
            code += "  jump " + end_label + "\n";
        }
        terminated = then_terminated && else_res.terminated;
    } else {
        terminated = false;  // 无 else，总会落到 end
    }
    
    if (!terminated) {
        code += end_label + ":\n";
    }
    
    return {code, "", terminated};
}

Result visit(WhileStmtAST* node) {
    if (!node) return {"", ""};
    
    std::string while_entry = new_label();
    std::string while_body = new_label();
    std::string end_label = new_label();
    
    // 压入循环栈，供 break/continue 使用
    loop_stack.push_back({while_entry, end_label});
    
    std::string code = "  jump " + while_entry + "\n";
    code += while_entry + ":\n";
    Result cond = visit(node->cond);
    std::string cond_op = cond.operand.empty() ? "0" : cond.operand;
    code += cond.code;
    code += "  br " + cond_op + ", " + while_body + ", " + end_label + "\n";
    
    code += while_body + ":\n";
    Result body = visit(node->body);
    code += body.code;
    if (!body.terminated) {
        code += "  jump " + while_entry + "\n";
    }
    
    loop_stack.pop_back();
    
    code += end_label + ":\n";
    
    return {code, "", false};  // while 不保证终止
}

Result visit(BreakAST* node) {
    (void)node;
    if (loop_stack.empty()) return {"", ""};  // 语义错误，测试保证不出现
    return {"  jump " + loop_stack.back().second + "\n", "", true};
}

Result visit(ContinueAST* node) {
    (void)node;
    if (loop_stack.empty()) return {"", ""};
    return {"  jump " + loop_stack.back().first + "\n", "", true};
}

Result visit(BaseAST* node) {
    if (!node) return {"", ""}; 
    switch (node->kind) {
        case ASTKind::COMP_UNIT: return visit(static_cast<CompUnitAST*>(node));
        case ASTKind::FUNC_DEF: return visit(static_cast<FuncDefAST*>(node));
        case ASTKind::BLOCK: return visit(static_cast<BlockAST*>(node));
        case ASTKind::RETURN: return visit(static_cast<ReturnAST*>(node));
        case ASTKind::VAR_DEF: return visit(static_cast<VarDefAST*>(node));
        case ASTKind::ASSIGN: return visit(static_cast<AssignAST*>(node));
        case ASTKind::VAR_REF: return visit(static_cast<VarRefAST*>(node));
        case ASTKind::NUMBER: return visit(static_cast<NumberAST*>(node));
        case ASTKind::BINARY: return visit(static_cast<BinaryExpAST*>(node));
        case ASTKind::UNARY: return visit(static_cast<UnaryExpAST*>(node));
        case ASTKind::EXP_STMT: return visit(static_cast<ExpStmtAST*>(node));
        case ASTKind::IF_STMT: return visit(static_cast<IfStmtAST*>(node));
        case ASTKind::WHILE_STMT: return visit(static_cast<WhileStmtAST*>(node));
        case ASTKind::BREAK: return visit(static_cast<BreakAST*>(node));
        case ASTKind::CONTINUE: return visit(static_cast<ContinueAST*>(node));
        case ASTKind::FUNC_CALL: return visit(static_cast<CallAST*>(node));
        case ASTKind::FUNC_PARAM: return visit(static_cast<FuncParamAST*>(node));
        case ASTKind::ARRAY_REF: return visit(static_cast<ArrayRefAST*>(node));
        default: return {"", ""};
    }
}

std::string generate_koopa_ir(CompUnitAST* root) {
    temp_counter = 0;
    block_counter = 0;
    var_counter = 0;
    scope_stack.clear();
    const_stack.clear();
    loop_stack.clear();   
    var_info_stack.clear();
    var_info_stack.push_back({});
    global_info.clear();
    func_is_void.clear();
    Result res = visit(root);
    return res.code;
}