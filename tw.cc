#include <string>
#include <string_view>
#include <ranges>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <expected>
#include <charconv>

namespace fs = std::filesystem;

enum class Kind { right, left, inc, dec, out, in, start, end, eof };

enum class Stage { scan, parse, optimization, analysis, codegen, assembler, linker };

enum class Eof : int { MinusOne = -1, Zero = 0, Unchanged = 1 };

struct Token {
  Kind kind;
  int count = 1;
  int line, col;
};

enum class Action { compile, help, version };

struct Options {
  Action action = Action::compile;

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

void compileError(std::string file, int line, int col, std::string msg){
  std::cerr << file << ':' << line << ':' << col << ": error: " << msg;
}

void help(){

}

void version(){

}

std::expected<Options, std::string> parseArgs(int argc, char* argv[]){
  Options opts;
  for (int i = 1; i < argc; i++){
    std::string arg = argv[i];
    if (arg.length() > 1 && arg[0] == '-'){
        switch (arg[1]){
          case '-': {
            std::string flag_name = arg.substr(2);
            if (flag_name.empty()){
              return std::unexpected("unknown option '--'");
            } else if (flag_name == "save-temps"){
              opts.saveTemps = true;
            } else if (flag_name == "dynamic-tape"){
              opts.dynamicTape = true;
            } else if (flag_name == "bounds-check"){
              opts.boundsCheck = true;
            } else if (flag_name == "verbose"){
              opts.verbose = true;
            } else if (flag_name == "help"){
              opts.action = Action::help;
              return opts;
            } else if (flag_name == "version"){
              opts.action = Action::version;
              return opts;
            } else {
              auto eq = flag_name.find('=');
              std::string name = flag_name.substr(0, eq);
              std::string value = eq == std::string::npos ? "" : flag_name.substr(eq + 1);
              if (name == "emit"){
                if (value.empty()){
                  return std::unexpected("missing value for '--emit'");
                }
                for (const auto part : std::views::split(value, ',')) {
                  std::string_view word(part.begin(), part.end());
                  if (word == "tokens"){
                    opts.emit_tokens = true;
                  } else if (word == "ast"){
                    opts.emit_ast = true;
                  } else if (word == "asm"){
                    opts.emit_asm = true;
                  } else {
                    if (word.empty()){
                      return std::unexpected("empty value in '--emit' list");
                    } else {
                      return std::unexpected("invalid value '" + std::string(word) + "' for '--emit' (expected tokens, ast or asm)");
                    }
                  }
                }
              } else if (name == "tape-size"){
                if (value.empty()){
                  return std::unexpected("missing value for '--tape-size'");
                } else {
                  int size;
                  auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), size);
                  if (ec != std::errc{} || ptr != value.data() + value.size() || size <= 0){
                    return std::unexpected("invalid value '" + value + "' for 'tape-size'");
                  }
                  opts.tapeSize = size;
                }
              } else if (name == "cell-size"){
                if (value.empty()){
                  return std::unexpected("missing value for '--cell-size'");
                } else {
                  if (value.empty()){
                    return std::unexpected("missing value for '--cell-size'");
                  }
                  int bits = 0;
                  auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), bits);
                  if (ec != std::errc{} || ptr != value.data() + value.size()
                      || (bits != 8 && bits != 16 && bits != 32)){
                    return std::unexpected("'--cell-size' must be 8, 16 or 32");
                  }
                  opts.cellBits = bits;
                }
              } else if (name == "eof"){
                if (value.empty()){
                  return std::unexpected("missing value for '--eof'");
                } else {
                  if (value == "0"){
                    opts.eof = Eof::Zero;
                  } else if (value == "-1"){
                    opts.eof = Eof::MinusOne;
                  } else if (value == "unchanged"){
                    opts.eof = Eof::Unchanged;
                  } else {
                    return std::unexpected("invalid value '" + value + "' for '--eof' (expected 0, -1 or unchanged)");
                  }
                }
              } else {
                return std::unexpected("unknown option '--" + flag_name + "'");
              }
            }
            break;
          }
          case 'o': {
            if (opts.outputFile.empty()){
              std::string next_arg = "";
              if (arg.length() == 2){
                if (i + 1 >= argc){
                  return std::unexpected("missing filename after '-o'");
                }
                i += 1;
                next_arg = argv[i];
              } else {
                next_arg = arg.substr(2);
              }
              if (next_arg.empty()){
                return std::unexpected("missing filename after '-o'");
              }
              opts.outputFile = next_arg;
            } else {
              return std::unexpected("output filename specified twice");
            }
            break;
          }
          case 'S':
            if (arg.length() != 2){ 
              return std::unexpected("unknown option '" + arg + "'");
            };
            opts.stop = Stage::codegen;
            break;
          case 'c':
            if (arg.length() != 2){ 
              return std::unexpected("unknown option '" + arg + "'");
            };
            opts.stop = Stage::assembler;
            break;
          case 'O':
            if (arg.length() != 3){ 
              return std::unexpected("unknown option '" + arg + "'");
            };
            if (arg[2] == '0'){
              opts.optlevel = 0;
            } else if (arg[2] == '1'){
              opts.optlevel = 1;
            } else {
              return std::unexpected("unknown option '" + arg + "'");
            }
            break;
          case 'v':
            if (arg.length() != 2){ 
              return std::unexpected("unknown option '" + arg + "'");
            };
            opts.verbose = true;
            break;
          case 'h':
            if (arg.length() != 2){ 
              return std::unexpected("unknown option '" + arg + "'");
            } else {
              opts.action = Action::help;
              return opts;
            }
          default:
            return std::unexpected("unknown option '" + arg + "'");
        }
    } else {
      if (arg.empty()){
        return std::unexpected("empty input filename");
      }
      if (opts.inputFile.empty()){
        opts.inputFile = arg;
      } else {
        return std::unexpected("multiple input files ('" + opts.inputFile + "', '" + arg + "')");
      }
    }
  }
  if (opts.inputFile == opts.outputFile){
    return std::unexpected("output file '" + opts.outputFile + "' is the input file");
  }
  if (opts.inputFile.empty()){
    return std::unexpected("no input file");
  }
  return opts;
}

std::string readFile(const std::string& path){
  std::ifstream file(path, std::ios::binary);
  if (!file){
    throw std::runtime_error("Could not open file: " + path);
  }
  return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

std::vector<Token> scan(const std::string code){
  std::vector<Token> tokens;
  int line = 1;
  int col = 1;
  for (int i = 0; i < code.length(); i++){
    Token token;
    token.line = line;
    token.col = col;
    switch (code[i]){
      case '>':
        token.kind = Kind::right;
        break;
      case '<':
        token.kind = Kind::left;
        break;
      case '+':
        token.kind = Kind::inc;
        break;
      case '-':
        token.kind = Kind::dec;
        break;
      case '.':
        token.kind = Kind::out;
        break;
      case ',':
        token.kind = Kind::in;
        break;
      case '[':
        token.kind = Kind::start;
        break;
      case ']':
        token.kind = Kind::end;
        break;
      case '\n':
        line += 1;
        col = 1;
        continue;
      default:
        col += 1;
        continue;
    }
    tokens.push_back(token);
  }
  Token eof_token;
  eof_token.line = line;
  eof_token.col = col;
  eof_token.kind = Kind::eof;
  tokens.push_back(eof_token);
  return tokens;
}

struct parseMessage {
  bool res;
  int line, col;
  std::string msg;
};

parseMessage parse(std::vector<Token> code){
  parseMessage msg;
  int brackets = 0;
  for (int i = 0; i < code.size(); i++){
    if (code[i].kind == Kind::start){
      brackets += 1;
    } else if (code[i].kind == Kind::end){
      brackets -= 1;
      if (brackets < 0){
        msg.res = false;
        msg.line = code[i].line;
        msg.col = code[i].col;
        msg.msg = "unmatched ']'";
        return msg;
      }
    }
  }
  if (brackets == 0){
    msg.res = true;
    return msg;
  } else {
    msg.res = false;
    int bracket = 0;
    for (int i = 0; i < code.size(); i++){
      if (code[i].kind == Kind::start){
        bracket += 1;
        if (bracket == brackets){
          msg.res = false;
          msg.line = code[i].line;
          msg.col = code[i].col;
          msg.msg = "unmatched '['";
          return msg;
        }
      } else if (code[i].kind == Kind::end){
        bracket -= 1;
      }
    }
  }
}

std::vector<Token> optimize(std::vector<Token> code){
  Token prev = code[0];
  int count = 1;
  std::vector<Token> tokens;
  for (int i = 1; i < code.size(); i++){
    if (code[i].kind == prev.kind){
      count += 1;
    } else {
      prev.count = count;
      tokens.push_back(prev);
      prev = code[i];
      count = 1;
    }
  }
  prev.count = count;
  tokens.push_back(prev);
  return tokens;
}

int main(int argc, char* argv[]) {
  auto opts = parseArgs(argc, argv);
  if (!opts){
    std::cerr << "tw: error: " << opts.error() << '\n';
    return 1;
  }
  switch (opts->action){
    case Action::help:      help();     return 0;
    case Action::version:   version();  return 0;
    case Action::compile:   break;
  }

  if (opts->inputFile != "-" && !opts->inputFile.ends_with(".bf") && !opts->inputFile.ends_with(".b")){
    std::cerr << "tw: warning: '" << opts->inputFile << "' does not have a '.bf' or '.b' extension" << std::endl;
  }

  std::string code;
  std::string path = opts->inputFile;

  if (path != "-"){
    std::error_code file_error;

    if (!fs::exists(path, file_error)){
      std::cerr << "cannot open '" << path << "': no such file" << '\n';
      return 1;
    }

    if (fs::is_directory(path, file_error)){
      std::cerr << "'" << path << "' is a directory" << '\n';
      return 1;
    }

    try {
      code = readFile(path);
    } catch (const std::exception&){
      std::cerr << "cannot open '" << path << "'" << '\n';
      return 1;
    }
  } else {
    code = std::string(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
  }

  if (!opts->outputFile.empty()){
    std::ofstream out(opts->outputFile, std::ios::binary);
    if (!out){
      std::cerr << "cannot write '" << opts->outputFile << "'" << '\n';
      return 1;
    }
  }

  std::vector<Token> tokens = scan(code);

  parseMessage parsed = parse(tokens);
  if (!parsed.res){
    compileError(opts->inputFile, parsed.line, parsed.col, parsed.msg);
    return 1;
  }

  if (opts->optlevel == 1){
    tokens = optimize(tokens);
  }

  return 0;
}