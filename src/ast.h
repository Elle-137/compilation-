#pragma once
#include <string>
#include <vector>

enum class ASTKind {
    COMP_UNIT, FUNC_DEF, BLOCK, RETURN, VAR_DEF, ASSIGN, VAR_REF, BINARY, UNARY, NUMBER, EXP_STMT, IF_STMT, WHILE_STMT, BREAK, CONTINUE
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
    BaseAST* init_val;
    VarDefAST(const char* name, bool is_const, BaseAST* init_val) 
        : name(name ? name : ""), is_const(is_const), init_val(init_val) { kind = ASTKind::VAR_DEF; }
};

class AssignAST : public BaseAST {
public:
    std::string name;
    BaseAST* val;
    AssignAST(const char* name, BaseAST* val) 
        : name(name ? name : ""), val(val) { kind = ASTKind::ASSIGN; }
};

class VarRefAST : public BaseAST {
public:
    std::string name;
    VarRefAST(const char* name) : name(name ? name : "") { kind = ASTKind::VAR_REF; }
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
    BaseAST* body;
    FuncDefAST(const char* name, BaseAST* body) 
        : func_name(name), body(body) { kind = ASTKind::FUNC_DEF; }
};

class CompUnitAST : public BaseAST {
public:
    BaseAST* func_def;
    CompUnitAST(BaseAST* func_def) : func_def(func_def) { kind = ASTKind::COMP_UNIT; }
};