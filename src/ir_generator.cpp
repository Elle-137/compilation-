#include "ir_generator.h"
#include <iostream>
#include <string>
#include <vector>
#include <unordered_map>

static int temp_counter = 0;
static int block_counter = 0;
static int var_counter = 0; 

// 作用域栈
static std::vector<std::unordered_map<std::string, std::string>> scope_stack;

struct Result {
    std::string code;
    std::string operand;
};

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

Result visit(CompUnitAST* node) {
    if (!node) return {"", ""};
    if (node->func_def) return visit(node->func_def);
    return {"", ""};
}

Result visit(FuncDefAST* node) {
    if (!node) return {"", ""};
    scope_stack.clear();
    scope_stack.push_back({}); // 函数最外层作用域
    Result body = visit(node->body);
    std::string code = "fun @" + node->func_name + "(): i32 {\n%entry:\n";
    code += body.code;
    code += "}\n";
    return {code, ""};
}

Result visit(BlockAST* node) {
    if (!node) return {"", ""};
    
    // 根据标记决定是否创建新作用域
    if (node->is_scope) {
        scope_stack.push_back({}); // 进入新块
    }
    
    std::string code = "";
    for (auto stmt : node->stmts) {
        if (stmt) {
            Result res = visit(stmt);
            code += res.code;
        }
    }
    
    if (node->is_scope) {
        scope_stack.pop_back(); // 离开块
    }
    
    return {code, ""};
}

Result visit(VarDefAST* node) {
    if (!node || node->name.empty()) return {"", ""};
    // 生成唯一变量名，防止跨作用域重名冲突
    std::string unique_name = node->name + "_" + std::to_string(var_counter++);
    std::string alloc_name = "@" + unique_name;
    std::string code = "  " + alloc_name + " = alloc i32\n";
    
    if (node->init_val) {
        Result val = visit(node->init_val);
        code += val.code;
        std::string op = val.operand.empty() ? "0" : val.operand;
        code += "  store " + op + ", " + alloc_name + "\n";
    }
    scope_stack.back()[node->name] = alloc_name; // 存入当前作用域
    return {code, ""};
}

Result visit(AssignAST* node) {
    if (!node || node->name.empty()) return {"", ""};
    Result val = visit(node->val);
    std::string code = val.code;
    
    // 从内向外查找变量
    std::string alloc_name = "";
    for (auto it = scope_stack.rbegin(); it != scope_stack.rend(); ++it) {
        if (it->count(node->name)) {
            alloc_name = it->at(node->name);
            break;
        }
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
    if (alloc_name.empty()) return {"", "0"};
    
    std::string temp = "%" + std::to_string(temp_counter++);
    return {"  " + temp + " = load " + alloc_name + "\n", temp};
}

Result visit(ReturnAST* node) {
    if (!node) return {"", ""};
    Result exp = visit(node->exp);
    std::string code = exp.code + "  ret " + (exp.operand.empty() ? "0" : exp.operand) + "\n";
    return {code, ""};
}

Result visit(NumberAST* node) {
    if (!node) return {"", "0"};
    return {"", std::to_string(node->val)};
}

Result visit(BinaryExpAST* node) {
    if (!node) return {"", "0"};
    
    if (node->op == 'A' || node->op == 'O') {
        Result lhs = visit(node->lhs);
        Result rhs = visit(node->rhs);
        std::string lhs_op = lhs.operand.empty() ? "0" : lhs.operand;
        std::string rhs_op = rhs.operand.empty() ? "0" : rhs.operand;
        
        std::string temp1 = "%" + std::to_string(temp_counter++);
        std::string temp2 = "%" + std::to_string(temp_counter++);
        std::string temp3 = "%" + std::to_string(temp_counter++);
        
        std::string code = lhs.code + rhs.code;
        code += "  " + temp1 + " = ne " + lhs_op + ", 0\n";
        code += "  " + temp2 + " = ne " + rhs_op + ", 0\n";
        
        if (node->op == 'A') { 
            code += "  " + temp3 + " = and " + temp1 + ", " + temp2 + "\n";
        } else {               
            code += "  " + temp3 + " = or " + temp1 + ", " + temp2 + "\n";
        }
        return {code, temp3};
    }
    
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
        default: return {"", ""};
    }
}

std::string generate_koopa_ir(CompUnitAST* root) {
    temp_counter = 0;
    block_counter = 0;
    var_counter = 0;
    scope_stack.clear();
    Result res = visit(root);
    return res.code;
}