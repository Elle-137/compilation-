#include <iostream>
#include <fstream>
#include <string>
#include <memory>
#include "ast.h"
#include "ir_generator.h"
#include "koopa_generator.h"

extern int yyparse();
extern FILE* yyin;
extern std::unique_ptr<CompUnitAST> root;

int main(int argc, char* argv[]) {
    std::string input_path;
    std::string output_path;
    bool gen_asm = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-o" && i + 1 < argc) {
            output_path = argv[++i];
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
        std::cerr << "Parse failed." << std::endl;
        fclose(yyin);
        return 1;
    }
    fclose(yyin);

    std::string koopa_ir = "";
    if (root) {
        koopa_ir = generate_koopa_ir(root.get());
    }

    std::string final_output = "";
    if (gen_asm) {
        final_output = generate_riscv(koopa_ir);
    } else {
        final_output = koopa_ir;
    }

    if (!output_path.empty()) {
        std::ofstream outfile(output_path);
        outfile << final_output;
    } else {
        std::cout << final_output;
    }

    return 0;
}