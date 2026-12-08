%{
#include <iostream>
#include <string>
#include <memory>
#include <vector>
#include "ast.h"

extern int yylex();
extern std::vector<std::string> string_pool;
std::unique_ptr<CompUnitAST> root;
void yyerror(const char* s);

std::vector<BaseAST*> stmt_buffer;
%}

%union {
    int num;
    BaseAST* ast;
    char* str;
}

%token CONST 281
%token INT 258
%token RETURN 260
%token <num> NUMBER 261
%token LPAREN 262
%token RPAREN 263
%token LBRACE 264
%token RBRACE 265
%token SEMICOLON 266
%token PLUS 267
%token MINUS 268
%token STAR 269
%token SLASH 270
%token PERCENT 271
%token NOT 272
%token LT 273
%token GT 274
%token LE 275
%token GE 276
%token EQ 277
%token NE 278
%token LAND 279
%token LOR 280
%token ASSIGN 282
%token COMMA 284
%token <num> IDENT 283

%type <ast> CompUnit FuncDef Block StmtList Stmt Exp VarDef VarDefList VarDefItem

%left LOR
%left LAND
%left EQ NE
%left LT GT LE GE
%left PLUS MINUS
%left STAR SLASH PERCENT
%precedence UMINUS UPLUS NOT_PREC

%%

CompUnit: FuncDef { 
    root.reset(new CompUnitAST($1)); 
};

/* 函数名现在作为普通的 IDENT 处理，完美支持 int main = 5; */
FuncDef: INT IDENT LPAREN RPAREN Block {
    $$ = new FuncDefAST(string_pool[$2].c_str(), $5);
};

Block: LBRACE StmtList RBRACE { 
    auto* block = new BlockAST();
    for (auto s : stmt_buffer) block->addStmt(s);
    stmt_buffer.clear();
    $$ = block;
};

StmtList: /* empty */
        | StmtList Stmt { stmt_buffer.push_back($2); }
        ;

Stmt: RETURN Exp SEMICOLON { $$ = new ReturnAST($2); }
    | VarDef
    | IDENT ASSIGN Exp SEMICOLON { 
        $$ = new AssignAST(string_pool[$1].c_str(), $3); 
    }
    | Block { $$ = $1; }
    | SEMICOLON { $$ = new BlockAST(); }
    ;

VarDef: INT VarDefList SEMICOLON { $$ = $2; }
      | CONST INT VarDefList SEMICOLON { $$ = $3; }
      ;

VarDefList: VarDefItem { 
    auto* b = new BlockAST();
    b->is_scope = false; /* 临时打包容器，不开启新作用域 */
    b->addStmt($1);
    $$ = b;
}
| VarDefList COMMA VarDefItem {
    $$ = $1;
    static_cast<BlockAST*>($$)->addStmt($3);
}
;

VarDefItem: IDENT ASSIGN Exp { 
    $$ = new VarDefAST(string_pool[$1].c_str(), false, $3); 
}
| IDENT { 
    $$ = new VarDefAST(string_pool[$1].c_str(), false, nullptr); 
}
;

Exp: NUMBER { 
    $$ = new NumberAST($1); 
}
    | IDENT { 
        $$ = new VarRefAST(string_pool[$1].c_str()); 
    }
    | Exp PLUS Exp { $$ = new BinaryExpAST('+', $1, $3); }
    | Exp MINUS Exp { $$ = new BinaryExpAST('-', $1, $3); }
    | Exp STAR Exp { $$ = new BinaryExpAST('*', $1, $3); }
    | Exp SLASH Exp { $$ = new BinaryExpAST('/', $1, $3); }
    | Exp PERCENT Exp { $$ = new BinaryExpAST('%', $1, $3); }
    | Exp LT Exp { $$ = new BinaryExpAST('<', $1, $3); }
    | Exp GT Exp { $$ = new BinaryExpAST('>', $1, $3); }
    | Exp LE Exp { $$ = new BinaryExpAST('L', $1, $3); }
    | Exp GE Exp { $$ = new BinaryExpAST('G', $1, $3); }
    | Exp EQ Exp { $$ = new BinaryExpAST('E', $1, $3); }
    | Exp NE Exp { $$ = new BinaryExpAST('N', $1, $3); }
    | Exp LAND Exp { $$ = new BinaryExpAST('A', $1, $3); }
    | Exp LOR Exp { $$ = new BinaryExpAST('O', $1, $3); }
    | MINUS Exp %prec UMINUS { $$ = new UnaryExpAST('-', $2); }
    | PLUS Exp %prec UPLUS { $$ = new UnaryExpAST('+', $2); }
    | NOT Exp %prec NOT_PREC { $$ = new UnaryExpAST('!', $2); }
    | LPAREN Exp RPAREN { $$ = $2; }
    ;

%%
void yyerror(const char* s) {
    std::cerr << "Parse error: " << s << std::endl;
}