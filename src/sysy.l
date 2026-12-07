%option noyywrap nounput noinput

%{
#include <cstdlib>
extern int yylval_num;
%}

%%
[ \t\r\n]+        { /* 忽略空白符 */ }
"int"             { return 258; }
"main"            { return 259; }
"return"          { return 260; }
"("               { return 262; }
")"               { return 263; }
"{"               { return 264; }
"}"               { return 265; }
";"               { return 266; }

0[xX][0-9a-fA-F]+ { yylval_num = strtol(yytext, NULL, 16); return 261; }
0[0-7]*           { yylval_num = strtol(yytext, NULL, 8); return 261; }
[1-9][0-9]*       { yylval_num = strtol(yytext, NULL, 10); return 261; }
"0"               { yylval_num = 0; return 261; }

.                 { /* 忽略其他未知字符 */ }
%%