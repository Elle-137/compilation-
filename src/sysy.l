%option noyywrap nounput noinput

%{
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern union YYSTYPE {
    int num;
    void* ast;
    char* str;
} yylval;

std::vector<std::string> string_pool;
%}

%%
[ \t\r\n]+        { /* 忽略空白符 */ }
"//"[^\n]*        { /* 单行注释 */}
"/*"([^*]|\*+[^*/])*\*+"/" { /* 多行注释 */ }
"const"           { return 281; }
"int"             { return 258; }
"void"            { return 290; }
"return"          { return 260; }
"("               { return 262; }
")"               { return 263; }
"{"               { return 264; }
"}"               { return 265; }
"["               { return 291; }
"]"               { return 292; }
";"               { return 266; }
"+"               { return 267; }
"-"               { return 268; }
"*"               { return 269; }
"/"               { return 270; }
"%"               { return 271; }
"!"               { return 272; }
"<"               { return 273; }
">"               { return 274; }
"<="              { return 275; }
">="              { return 276; }
"=="              { return 277; }
"!="              { return 278; }
"&&"              { return 279; }
"||"              { return 280; }
"="               { return 282; }
","               { return 284; }
"if"              { return 285; }
"else"            { return 286; }
"while"           { return 287; }
"break"           { return 288; }
"continue"        { return 289; }

0[xX][0-9a-fA-F]+ { yylval.num = strtol(yytext, NULL, 16); return 261; }
0[0-7]*           { yylval.num = strtol(yytext, NULL, 8); return 261; }
[1-9][0-9]*       { yylval.num = strtol(yytext, NULL, 10); return 261; }

[a-zA-Z_][a-zA-Z0-9_]* { 
    string_pool.push_back(yytext);
    yylval.num = string_pool.size() - 1; 
    return 283; 
}

.                 { /* 忽略未知字符 */ }
%%