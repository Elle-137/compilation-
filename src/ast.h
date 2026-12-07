#pragma once
#include <string>

class BaseAST {
public:
    virtual ~BaseAST() = default;
};

class FuncDefAST : public BaseAST {
public:
    std::string func_name;
    int return_value;
};