%{
#include <iostream>
#include <memory>
#include "ast.h"

extern int yylex();
int yylval_num = 0;
std::unique_ptr<FuncDefAST> root;
void yyerror(const char* s);
%}

%union {
    int num;
}

%token INT 258
%token MAIN 259
%token RETURN 260
%token <num> NUMBER 261
%token LPAREN 262
%token RPAREN 263
%token LBRACE 264
%token RBRACE 265
%token SEMICOLON 266

%type <num> Exp
%type <num> Stmt

%%

CompUnit: FuncDef { };

FuncDef: INT MAIN LPAREN RPAREN LBRACE Stmt RBRACE {
    root = std::make_unique<FuncDefAST>();
    root->func_name = "main";
    root->return_value = $6;
};

Stmt: RETURN Exp SEMICOLON { $$ = $2; };

Exp: NUMBER { $$ = yylval_num; };

%%

void yyerror(const char* s) {
    std::cerr << "Parse error: " << s << std::endl;
}