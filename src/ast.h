#pragma once
#include <string>
#include <vector>

enum class ASTKind {
    COMP_UNIT, FUNC_DEF, BLOCK, RETURN, VAR_DEF, ASSIGN, VAR_REF, BINARY, UNARY, NUMBER, EXP_STMT, IF_STMT, WHILE_STMT, BREAK, CONTINUE,
    FUNC_CALL, FUNC_PARAM,ARRAY_DIM, INIT_LIST, ARRAY_REF
};

class BaseAST {
public:
    ASTKind kind;
    virtual ~BaseAST() = default;
};

class NumberAST : public BaseAST {
public:
    int val;
    NumberAST(int val) : val(val) { kind = ASTKind::NUMBER; }
};

class UnaryExpAST : public BaseAST {
public:
    char op;
    BaseAST* operand;
    UnaryExpAST(char op, BaseAST* operand) : op(op), operand(operand) { kind = ASTKind::UNARY; }
};

class BinaryExpAST : public BaseAST {
public:
    char op;
    BaseAST* lhs;
    BaseAST* rhs;
    BinaryExpAST(char op, BaseAST* lhs, BaseAST* rhs) 
        : op(op), lhs(lhs), rhs(rhs) { kind = ASTKind::BINARY; }
};

class ReturnAST : public BaseAST {
public:
    BaseAST* exp;
    ReturnAST(BaseAST* exp) : exp(exp) { kind = ASTKind::RETURN; }
};

class VarDefAST : public BaseAST {
public:
    std::string name;
    bool is_const;
    std::vector<BaseAST*> dims; // <--- 新增：存 ArrayDimAST
    BaseAST* init_val;
    
    VarDefAST(const char* name, bool is_const, BaseAST* init_val) 
        : name(name ? name : ""), is_const(is_const), init_val(init_val) { kind = ASTKind::VAR_DEF; }
        
    void addDim(BaseAST* dim) { if (dim) dims.push_back(dim); } // <--- 新增
};



class AssignAST : public BaseAST {
public:
    std::string name;
    std::vector<BaseAST*> indices; // 空 = 普通变量赋值；非空 = 数组元素赋值
    BaseAST* val;
    AssignAST(const char* name, BaseAST* val) 
        : name(name ? name : ""), val(val) { kind = ASTKind::ASSIGN; }
    void addIndex(BaseAST* idx) { if (idx) indices.push_back(idx); }
};

class VarRefAST : public BaseAST {
public:
    std::string name;
    VarRefAST(const char* name) : name(name ? name : "") { kind = ASTKind::VAR_REF; }
};
// 维度节点（如 [3] 中的 3）
class ArrayDimAST : public BaseAST {
public:
    BaseAST* length;
    ArrayDimAST(BaseAST* len) : length(len) { kind = ASTKind::ARRAY_DIM; }
};

// 数组下标访问（如 a[i][j]）
class ArrayRefAST : public BaseAST {
public:
    std::string name;
    std::vector<BaseAST*> indices;
    ArrayRefAST(const char* name) : name(name ? name : "") { kind = ASTKind::ARRAY_REF; }
    void addIndex(BaseAST* idx) { if (idx) indices.push_back(idx); }
};

// 初始化列表（如 {1, 2, {3, 4}}）
class InitListAST : public BaseAST {
public:
    std::vector<BaseAST*> elements;
    InitListAST() { kind = ASTKind::INIT_LIST; }
    void addElement(BaseAST* elem) { if (elem) elements.push_back(elem); }
};
// 表示函数定义时的形参，比如 int f(int a[][5])
class FuncParamAST : public BaseAST {
public:
    std::string name;
    std::vector<BaseAST*> dims; // 数组形参的维度
    FuncParamAST(const char* name) : name(name ? name : "") { kind = ASTKind::FUNC_PARAM; }
    void addDim(BaseAST* dim) { if (dim) dims.push_back(dim); }
};

// 表示函数调用，比如 f(a, 10)
class CallAST : public BaseAST {
public:
    std::string func_name;
    std::vector<BaseAST*> args;
    CallAST(const char* name) : func_name(name ? name : "") { kind = ASTKind::FUNC_CALL; }
    void addArg(BaseAST* arg) { if (arg) args.push_back(arg); }
};

class ExpStmtAST : public BaseAST {
public:
    BaseAST* exp;
    ExpStmtAST(BaseAST* exp) : exp(exp) { kind = ASTKind::EXP_STMT; }
};

class IfStmtAST : public BaseAST {
public:
    BaseAST* cond;
    BaseAST* then_stmt;
    BaseAST* else_stmt;   // 无 else 时为 nullptr
    IfStmtAST(BaseAST* cond, BaseAST* then_stmt, BaseAST* else_stmt)
        : cond(cond), then_stmt(then_stmt), else_stmt(else_stmt) { kind = ASTKind::IF_STMT; }
};

class WhileStmtAST : public BaseAST {
public:
    BaseAST* cond;
    BaseAST* body;
    WhileStmtAST(BaseAST* cond, BaseAST* body) : cond(cond), body(body) { kind = ASTKind::WHILE_STMT; }
};

class BreakAST : public BaseAST {
public:
    BreakAST() { kind = ASTKind::BREAK; }
};

class ContinueAST : public BaseAST {
public:
    ContinueAST() { kind = ASTKind::CONTINUE; }
};

class BlockAST : public BaseAST {
public:
    std::vector<BaseAST*> stmts;
    bool is_scope = true; // <--- 新增标志位，默认开启作用域
    void addStmt(BaseAST* stmt) { if (stmt) stmts.push_back(stmt); }
    BlockAST() { kind = ASTKind::BLOCK; }
};

class FuncDefAST : public BaseAST {
public:
    std::string func_name;
    std::vector<BaseAST*> params; 
    BaseAST* body;
    bool is_void; 
    FuncDefAST(const char* name, BaseAST* body, bool is_void = false) 
        : func_name(name), body(body), is_void(is_void) { kind = ASTKind::FUNC_DEF; }
    void addParam(BaseAST* param) { if (param) params.push_back(param); }
};

class CompUnitAST : public BaseAST {
public:
    std::vector<BaseAST*> items; // <--- 改为列表，可以存全局 VarDefAST 或 FuncDefAST
    CompUnitAST() { kind = ASTKind::COMP_UNIT; }
    void addItem(BaseAST* item) { if (item) items.push_back(item); }
};