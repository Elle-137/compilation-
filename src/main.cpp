#include <iostream>
#include <fstream>
#include <string>
#include <memory>
#include "ast.h"

extern int yyparse();
extern FILE* yyin;
extern std::unique_ptr<FuncDefAST> root;

int main(int argc, char* argv[]) {
    std::string input_path;
    std::string output_path;

    // 1. 解析参数
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-o" && i + 1 < argc) {
            output_path = argv[++i];
        } else if (arg[0] != '-') {
            input_path = arg;
        }
    }

    if (input_path.empty()) {
        std::cerr << "No input file." << std::endl;
        return 1;
    }

    // 2. 让 Flex 读取文件
    yyin = fopen(input_path.c_str(), "r");
    if (!yyin) {
        std::cerr << "Cannot open file." << std::endl;
        return 1;
    }

    // 3. 启动 Bison 解析（这里是 C 风格接口）
    if (yyparse() != 0) {
        std::cerr << "Parse failed." << std::endl;
        fclose(yyin);
        return 1;
    }
    fclose(yyin);

    // 4. 生成 Koopa IR
    std::string koopa_ir = "";
    if (root) {
        koopa_ir = "fun @" + root->func_name + "(): i32 {\n%entry:\n  ret " + std::to_string(root->return_value) + "\n}\n";
    }

    // 5. 输出结果
    if (!output_path.empty()) {
        std::ofstream outfile(output_path);
        outfile << koopa_ir;
    } else {
        std::cout << koopa_ir;
    }

    return 0;
}