#include <string>
#include <string_view>
#include <ranges>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

enum class Kind { left, right, inc, dec, out, in, start, end, eof, comment };

enum class Stage { scan, parse, codegen, assembler, linker };

enum class Eof : int { MinusOne = -1, Zero = 0, Unchanged = 1 };

struct Token {
  Kind kind;
  int line, col;
};

struct Options {
  std::string inputFile = "";
  std::string outputFile = "";

  Stage stop = Stage::linker;

  bool emit_tokens = false;
  bool emit_ast = false;
  bool emit_asm = false;

  int tapeSize = 30000;
  int cellBits = 8;
  bool dynamicTape = false;
  bool boundsCheck = false;

  int optlevel = 1;
  bool verbose = false;
  bool saveTemps = false;
  Eof eof = Eof::Unchanged;
};

void help(){

}

void version(){

}

int main(int argc, char* argv[]) {
  if (argc >= 2){
    Options compileOptions;
    for (int i = 1; i < argc; i++){
      std::string arg = argv[i];
      if (arg.length() > 1 && arg[0] == '-'){
          switch (arg[1]){
            case '-': {
              std::string flag_name = arg.substr(2);
              if (flag_name.empty()){
                std::cerr << "tw: error: unknown option \'--\'" << std::endl;
                return 1;
              } else if (flag_name == "save-temps"){
                compileOptions.saveTemps = true;
              } else if (flag_name == "dynamic-tape"){
                compileOptions.dynamicTape = true;
              } else if (flag_name == "bounds-check"){
                compileOptions.boundsCheck = true;
              } else if (flag_name == "verbose"){
                compileOptions.verbose = true;
              } else if (flag_name == "help"){
                help();
                return 0;
              } else if (flag_name == "version"){
                version();
                return 0;
              } else {
                auto eq = flag_name.find('=');
                std::string name = flag_name.substr(0, eq);
                std::string value = eq == std::string::npos ? "" : flag_name.substr(eq + 1);
                if (name == "emit"){
                  if (value.empty()){
                    std::cerr << "tw: error: missing value for \'--emit\'" << std::endl;
                    return 1;
                  }
                  for (const auto part : std::views::split(value, ',')) {
                    std::string_view word(part.begin(), part.end());
                    if (word == "tokens"){
                      compileOptions.emit_tokens = true;
                    } else if (word == "ast"){
                      compileOptions.emit_ast = true;
                    } else if (word == "asm"){
                      compileOptions.emit_asm = true;
                    } else {
                      if (word.empty()){
                        std::cerr << "tw: error: empty value in \'--emit\' list" << std::endl;
                      } else {
                        std::cerr << "tw: error: invalid value \'" << word << "\' for \'--emit\' (expected tokens, ast or asm)" << std::endl;
                      }
                      return 1;
                    }
                  }
                } else if (name == "tape-size"){
                  if (value.empty()){
                    std::cerr << "tw: error: missing value for \'--tape-size\'" << std::endl;
                    return 1;
                  } else {
                    try {
                      size_t pos = 0;
                      int size = std::stoi(value, &pos);
                      if (pos != value.size() || size <= 0){
                        throw std::invalid_argument("bad tape size");
                      }
                      compileOptions.tapeSize = size;
                    } catch (const std::exception&) {
                      std::cerr << "tw: error: invalid value \'" << value << "\' for \'--tape-size\'" << std::endl;
                      return 1;
                    }
                  }
                } else if (name == "cell-size"){
                  if (value.empty()){
                    std::cerr << "tw: error: missing value for \'--cell-size\'" << std::endl;
                    return 1;
                  } else {
                    try {
                      size_t pos = 0;
                      int bits = std::stoi(value, &pos);
                      if (pos != value.size() || (bits != 8 && bits != 16 && bits != 32)){
                        throw std::invalid_argument("\'--cell-size\' must be 8, 16 or 32");
                      }
                      compileOptions.cellBits = bits;
                    } catch (const std::exception&) {
                      std::cerr << "tw: error: \'--cell-size\' must be 8, 16 or 32" << std::endl;
                      return 1;
                    }
                  }
                } else if (name == "eof"){
                  if (value.empty()){
                    std::cerr << "tw: error: missing value for \'--eof\'" << std::endl;
                    return 1;
                  } else {
                    if (value == "0"){
                      compileOptions.eof = Eof::Zero;
                    } else if (value == "-1"){
                      compileOptions.eof = Eof::MinusOne;
                    } else if (value == "unchanged"){
                      compileOptions.eof = Eof::Unchanged;
                    } else {
                      std::cerr << "tw: error: invalid value \'" << value << "\' for \'--eof\' (expected 0, -1 or unchanged)" << std::endl;
                      return 1;
                    }
                  }
                } else {
                  std::cerr << "tw: error: unknown option \'--" << flag_name << "\'" << std::endl;
                  return 1;
                }
              }
              break;
            }
            case 'o': {
              if (compileOptions.outputFile.empty()){
                std::string next_arg = "";
                if (arg.length() == 2){
                  if (i + 1 >= argc){
                    std::cerr << "tw: error: missing filename after '-o'" << std::endl;
                    return 1;
                  }
                  i += 1;
                  next_arg = argv[i];
                } else {
                  next_arg = arg.substr(2);
                }
                if (next_arg.empty()){
                  std::cerr << "tw: error: missing filename after '-o'" << std::endl;
                  return 1;
                }
                compileOptions.outputFile = next_arg;
              } else {
                std::cerr << "tw: error: output filename specified twice" << std::endl;
                return 1;
              }
              break;
            }
            case 'S':
              if (arg.length() != 2){ 
                std::cerr << "tw: error: unknown option \'" << arg << "\'" << std::endl;
                return 1;
              };
              compileOptions.stop = Stage::codegen;
              break;
            case 'c':
              if (arg.length() != 2){ 
                std::cerr << "tw: error: unknown option \'" << arg << "\'" << std::endl;
                return 1;
              };
              compileOptions.stop = Stage::assembler;
              break;
            case 'O':
              if (arg.length() != 3){ 
                std::cerr << "tw: error: unknown option \'" << arg << "\'" << std::endl;
                return 1;
              };
              if (arg[2] == '0'){
                compileOptions.optlevel = 0;
              } else if (arg[2] == '1'){
                compileOptions.optlevel = 1;
              } else {
                std::cerr << "tw: error: unknown option \'" << arg << "\'" << std::endl;
                return 1;
              }
              break;
            case 'v':
              if (arg.length() != 2){ 
                std::cerr << "tw: error: unknown option \'" << arg << "\'" << std::endl;
                return 1;
              };
              compileOptions.verbose = true;
              break;
            case 'h':
              if (arg.length() != 2){ 
                std::cerr << "tw: error: unknown option \'" << arg << "\'" << std::endl;
                return 1;
              };
              help();
              return 0;
            default:
              std::cerr << "tw: error: unknown option \'" << arg << "\'" << std::endl;
              return 1;
          }
      } else {
        if (arg.empty()){
          std::cerr << "tw: error: empty input filename" << std::endl;
          return 1;
        }
        if (compileOptions.inputFile.empty()){
          if (arg != "-" && !arg.ends_with(".bf") && !arg.ends_with(".b")){
            std::cerr << "tw: warning: \'" << arg << "\' does not have a \'.bf\' or \'.b\' extension" << std::endl;
          } 
          compileOptions.inputFile = arg;
        } else {
          std::cerr << "tw: error: multiple input files (\'" << compileOptions.inputFile << "\', \'" << arg << "\')" << std::endl;
          return 1;
        }
      }
    }
    // post-loop
  } else {
    std::cerr << "tw: error: no input file" << std::endl;
    return 1;
  }
  return 0;
}