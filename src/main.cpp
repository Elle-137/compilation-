#include <iostream>
#include <fstream>
#include <string>
#include <memory>
#include "ast.h"
#include "koopa_generator.h"

extern int yyparse();
extern FILE* yyin;
extern std::unique_ptr<FuncDefAST> root;
//现在 main.cpp 只需要负责解析参数、生成 IR 字符串，然后调用上面的接口

int main(int argc, char* argv[]) {
    std::string input_path;
    std::string output_path;
    bool gen_asm = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-o" && i + 1 < argc) {
            output_path = argv[++i];
        } else if (arg == "-koopa") {
            gen_asm = false;
        } else if (arg == "-riscv") {
            gen_asm = true;
        } else if (arg[0] != '-') {
            input_path = arg;
        }
    }

    if (input_path.empty()) return 1;

    yyin = fopen(input_path.c_str(), "r");
    if (!yyin) return 1;
    if (yyparse() != 0) {
        fclose(yyin);
        return 1;
    }
    fclose(yyin);

    // 1. 生成 Koopa IR 字符串
    std::string koopa_ir = "";
    if (root) {
        koopa_ir = "fun @" + root->func_name + "(): i32 {\n%entry:\n  ret " + std::to_string(root->return_value) + "\n}\n";
    }

    std::string final_output = "";

    // 2. 根据参数决定输出 Koopa IR 还是 RISC-V 汇编
    if (gen_asm) {
        final_output = generate_riscv(koopa_ir);
    } else {
        final_output = koopa_ir;
    }

    // 3. 统一输出
    if (!output_path.empty()) {
        std::ofstream outfile(output_path);
        outfile << final_output;
    } else {
        std::cout << final_output;
    }

    return 0;
}