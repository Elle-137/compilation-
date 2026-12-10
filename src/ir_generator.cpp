#include "ir_generator.h"
#include <iostream>
#include <string>
#include <vector>
#include <unordered_map>
#include <utility>

static int temp_counter = 0;
static int block_counter = 0;
static int var_counter = 0;
static bool is_global_scope = false; 
// 专门用来存全局变量
static std::unordered_map<std::string, std::string> global_vars;
static std::unordered_map<std::string, int> const_global_values; // 存全局常量的值

// 作用域栈
static std::vector<std::unordered_map<std::string, std::string>> scope_stack;
//循环栈
static std::vector<std::pair<std::string, std::string>> loop_stack;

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

// 专门用来在编译期计算常量表达式
int eval_const(BaseAST* node) {
    if (!node) return 0;
    if (node->kind == ASTKind::NUMBER) return static_cast<NumberAST*>(node)->val;
    if (node->kind == ASTKind::VAR_REF) {
        std::string name = static_cast<VarRefAST*>(node)->name;
        if (const_global_values.count(name)) {
            return const_global_values[name];
        }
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
    code += "decl @getint(): i32\n";
    code += "decl @getch(): i32\n";
    code += "decl @getarray(*i32): i32\n";
    code += "decl @putint(i32): i32\n";
    code += "decl @putch(i32): i32\n";
    code += "decl @putarray(i32, *i32): i32\n";
    code += "decl @starttime(): i32\n";
    code += "decl @stoptime(): i32\n";
    
    for (auto* item : node->items) {
        if (item->kind == ASTKind::FUNC_DEF) {
            is_global_scope = false; 
            Result res = visit(item);
            code += res.code;
        } else {
            is_global_scope = true;  
            Result res = visit(item);
            code += res.code;
        }
    }
    is_global_scope = false;
    return {code, ""};
}

Result visit(FuncDefAST* node) {
    if (!node) return {"", ""};
    scope_stack.clear();
    scope_stack.push_back({}); // 函数最外层作用域
    
    std::string params_str = "";
    std::string entry_code = "";
    
    // 1. 处理函数参数 (形参)
    for (size_t i = 0; i < node->params.size(); ++i) {
        auto* param = static_cast<FuncParamAST*>(node->params[i]);
        if (i > 0) params_str += ", ";
        params_str += "@" + param->name + ": i32"; 
        
        std::string alloc_name = "%" + param->name + "_" + std::to_string(var_counter++);
        entry_code += "  " + alloc_name + " = alloc i32\n";
        entry_code += "  store @" + param->name + ", " + alloc_name + "\n";
        
        scope_stack.back()[param->name] = alloc_name;
    }
    
    Result body = visit(node->body);
    std::string code = "fun @" + node->func_name + "(" + params_str + "): i32 {\n%entry:\n";
    code += entry_code;
    code += body.code;
    
    // 如果函数体没有终结指令（没有 return），必须补一个 ret 0！
    if (!body.terminated) {
        code += "  ret 0\n";
    }
    
    code += "}\n";
    return {code, ""};
}

Result visit(BlockAST* node) {
    if (!node) return {"", ""};
    
    if (node->is_scope) {
        scope_stack.push_back({}); // 进入新块
    }
    
    std::string code = "";
    bool terminated = false;
    for (auto stmt : node->stmts) {
        if (stmt && !terminated) {  // 已终止则跳过后续不可达语句
            Result res = visit(stmt);
            code += res.code;
            terminated = res.terminated;
        }
    }
    
    if (node->is_scope) {
        scope_stack.pop_back(); // 离开块
    }
    
    return {code, "", terminated};
}

Result visit(VarDefAST* node) {
    if (!node || node->name.empty()) return {"", ""};
    
        if (is_global_scope) {
        std::string code = "global @" + node->name + " = alloc i32";
        if (node->init_val) {
            int val = eval_const(node->init_val);
            code += ", " + std::to_string(val);
            // 【新增】存入全局常量表，供后续变量引用
            const_global_values[node->name] = val; 
        } else {
            code += ", 0"; 
        }
        code += "\n";
        global_vars[node->name] = "@" + node->name; 
        return {code, ""};
    }
   
    
    // 局部变量处理 
    std::string unique_name = node->name + "_" + std::to_string(var_counter++);
    std::string alloc_name = "%" + unique_name;
    std::string code = "  " + alloc_name + " = alloc i32\n";
    
    if (node->init_val) {
        Result val = visit(node->init_val);
        code += val.code;
        std::string op = val.operand.empty() ? "0" : val.operand;
        code += "  store " + op + ", " + alloc_name + "\n";
    }
    scope_stack.back()[node->name] = alloc_name;
    return {code, ""};
}

Result visit(CallAST* node) {
    if (!node) return {"", "0"};
    std::string code = "";
    std::string args_str = "";
    
    // 1. 递归解析每一个实参
    for (size_t i = 0; i < node->args.size(); ++i) {
        Result arg = visit(node->args[i]);
        code += arg.code;
        if (i > 0) args_str += ", ";
        args_str += arg.operand.empty() ? "0" : arg.operand;
    }
    
    // 2. 生成 call 指令，返回值赋给一个新的临时变量
    std::string temp = "%" + std::to_string(temp_counter++);
    code += "  " + temp + " = call @" + node->func_name + "(" + args_str + ")\n";
    return {code, temp};
}

Result visit(FuncParamAST* node) {
    if (!node) return {"", ""};
    return {"", ""}; // 在通用遍历中直接返回空，因为参数是在 FuncDef 里特判处理的
}

Result visit(AssignAST* node) {
    if (!node || node->name.empty()) return {"", ""};
    Result val = visit(node->val);
    std::string code = val.code;
    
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
    if (alloc_name.empty()) return {code, ""}; 
    
    std::string op = val.operand.empty() ? "0" : val.operand;
    code += "  store " + op + ", " + alloc_name + "\n";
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

Result visit(ReturnAST* node) {
    if (!node) return {"", ""};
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
        default: return {"", ""};
    }
}

std::string generate_koopa_ir(CompUnitAST* root) {
    temp_counter = 0;
    block_counter = 0;
    var_counter = 0;
    scope_stack.clear();
    loop_stack.clear();   
    Result res = visit(root);
    return res.code;
}