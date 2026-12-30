#include <string>
#include <string_view>
#include <format>
#include <ranges>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <expected>
#include <charconv>
#include <vector>
#include <stdexcept>
#include <sstream>

namespace fs = std::filesystem;

enum class Kind { right, left, inc, dec, out, in, start, end };

enum class Stage { scan, parse, optimization, codegen, assembler, linker };

enum class Eof : int { MinusOne = -1, Zero = 0, Unchanged = 1 };

struct Token {
  Kind kind;
  int count = 1;
  int line, col;
  int partner = -1;
};

struct Error { int line, col; std::string msg; };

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

void compileError(const std::string& file, int line, int col, const std::string& msg) {
  std::cerr << file << ':' << line << ':' << col << ": error: " << msg << '\n';
}

void help() {

}

void version() {

}

std::expected<Options, std::string> parseArgs(int argc, char* argv[]) {
  Options opts;
  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];
    if (arg.length() > 1 && arg[0] == '-') {
        switch (arg[1]) {
          case '-': {
            std::string flag_name = arg.substr(2);
            if (flag_name.empty()) {
              return std::unexpected("unknown option '--'");
            } else if (flag_name == "save-temps") {
              opts.saveTemps = true;
            } else if (flag_name == "dynamic-tape") {
              opts.dynamicTape = true;
            } else if (flag_name == "bounds-check") {
              opts.boundsCheck = true;
            } else if (flag_name == "verbose") {
              opts.verbose = true;
            } else if (flag_name == "help") {
              opts.action = Action::help;
              return opts;
            } else if (flag_name == "version") {
              opts.action = Action::version;
              return opts;
            } else {
              auto eq = flag_name.find('=');
              std::string name = flag_name.substr(0, eq);
              std::string value = eq == std::string::npos ? "" : flag_name.substr(eq + 1);
              if (name == "emit") {
                if (value.empty()) {
                  return std::unexpected("missing value for '--emit'");
                }
                for (const auto part : std::views::split(value, ',')) {
                  std::string_view word(part.begin(), part.end());
                  if (word == "tokens") {
                    opts.emit_tokens = true;
                  } else if (word == "ast") {
                    opts.emit_ast = true;
                  } else if (word == "asm") {
                    opts.emit_asm = true;
                  } else {
                    if (word.empty()) {
                      return std::unexpected("empty value in '--emit' list");
                    } else {
                      return std::unexpected("invalid value '" + std::string(word) + "' for '--emit' (expected tokens, ast or asm)");
                    }
                  }
                }
              } else if (name == "tape-size") {
                if (value.empty()) {
                  return std::unexpected("missing value for '--tape-size'");
                } else {
                  int size;
                  auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), size);
                  if (ec != std::errc{} || ptr != value.data() + value.size() || size <= 0) {
                    return std::unexpected("invalid value '" + value + "' for '--tape-size'");
                  }
                  opts.tapeSize = size;
                }
              } else if (name == "cell-size") {
                if (value.empty()) {
                  return std::unexpected("missing value for '--cell-size'");
                } else {
                  int bits = 0;
                  auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), bits);
                  if (ec != std::errc{} || ptr != value.data() + value.size()
                      || (bits != 8 && bits != 16 && bits != 32)) {
                    return std::unexpected("'--cell-size' must be 8, 16 or 32");
                  }
                  opts.cellBits = bits;
                }
              } else if (name == "eof") {
                if (value.empty()) {
                  return std::unexpected("missing value for '--eof'");
                } else {
                  if (value == "0") {
                    opts.eof = Eof::Zero;
                  } else if (value == "-1") {
                    opts.eof = Eof::MinusOne;
                  } else if (value == "unchanged") {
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
            if (opts.outputFile.empty()) {
              std::string next_arg = "";
              if (arg.length() == 2) {
                if (i + 1 >= argc) {
                  return std::unexpected("missing filename after '-o'");
                }
                i++;
                next_arg = argv[i];
              } else {
                next_arg = arg.substr(2);
              }
              if (next_arg.empty()) {
                return std::unexpected("missing filename after '-o'");
              }
              opts.outputFile = next_arg;
            } else {
              return std::unexpected("output filename specified twice");
            }
            break;
          }
          case 'S':
            if (arg.length() != 2) { 
              return std::unexpected("unknown option '" + arg + "'");
            };
            opts.stop = Stage::codegen;
            break;
          case 'c':
            if (arg.length() != 2) { 
              return std::unexpected("unknown option '" + arg + "'");
            };
            opts.stop = Stage::assembler;
            break;
          case 'O':
            if (arg.length() != 3) { 
              return std::unexpected("unknown option '" + arg + "'");
            };
            if (arg[2] == '0') {
              opts.optlevel = 0;
            } else if (arg[2] == '1') {
              opts.optlevel = 1;
            } else {
              return std::unexpected("unknown option '" + arg + "'");
            }
            break;
          case 'v':
            if (arg.length() != 2) { 
              return std::unexpected("unknown option '" + arg + "'");
            };
            opts.verbose = true;
            break;
          case 'h':
            if (arg.length() != 2) { 
              return std::unexpected("unknown option '" + arg + "'");
            } else {
              opts.action = Action::help;
              return opts;
            }
          default:
            return std::unexpected("unknown option '" + arg + "'");
        }
    } else {
      if (arg.empty()) {
        return std::unexpected("empty input filename");
      }
      if (opts.inputFile.empty()) {
        opts.inputFile = arg;
      } else {
        return std::unexpected("multiple input files ('" + opts.inputFile + "', '" + arg + "')");
      }
    }
  }
  if (opts.inputFile.empty()) {
    return std::unexpected("no input file");
  }
  if (opts.inputFile == opts.outputFile) {
    return std::unexpected("output file '" + opts.outputFile + "' is the input file");
  }
  return opts;
}

std::string readFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    throw std::runtime_error("Could not open file: " + path);
  }
  return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

std::vector<Token> scan(const std::string& code) {
  std::vector<Token> tokens;
  int line = 1;
  int col = 1;
  for (int i = 0; i < code.length(); i++) {
    Token token;
    token.line = line;
    token.col = col;
    switch (code[i]) {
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
        line ++;
        col = 1;
        continue;
      default:
        col ++;
        continue;
    }
    tokens.push_back(token);
    col++;
  }
  return tokens;
}

std::vector<Error> parse(std::vector<Token>& code) {
  std::vector<Error> errors;
  std::vector<int> stack;
  for (int i = 0; i < code.size(); i++) {
    if (code[i].kind == Kind::start) {
      stack.push_back(i);
    } else if (code[i].kind == Kind::end) {
      if (stack.empty()) {
        errors.push_back({code[i].line, code[i].col, "unmatched ']'"});
      } else {
        int j = stack.back();
        stack.pop_back();
        code[j].partner = i;
        code[i].partner = j;
      }
    }
  }
  for (int j : stack) errors.push_back({code[j].line, code[j].col, "unmatched '['"});
  return errors;
}

std::vector<Token> optimize(const std::vector<Token>& code) {
  std::vector<Token> tokens;
  if (code.empty()) {
    return tokens;
  }
  Token prev = code[0];
  int count = 1;
  for (int i = 1; i < code.size(); i++) {
    if (code[i].kind != prev.kind || prev.kind == Kind::start || prev.kind == Kind::end || prev.kind == Kind::out || prev.kind == Kind::in) {
      prev.count = count;
      tokens.push_back(prev);
      prev = code[i];
      count = 1;
    } else {
      count++;
    }
  }
  prev.count = count;
  tokens.push_back(prev);
  return tokens;
}

static std::string reserveDirective(int cellBits) {
  switch (cellBits) {
    case 8:  return "resb";
    case 16: return "resw";
    case 32: return "resd";
  }
  return "resb";
}

static std::string sizeDirective(int cellBits) {
  switch (cellBits) {
    case 8:  return "byte";
    case 16:  return "word";
    case 32:  return "dword";
  }
  return "byte";
}

static std::string raxDirective(int cellBits) {
  switch (cellBits) {
    case 8:  return "al";
    case 16:  return "ax";
    case 32:  return "eax";
  }
  return "al";
}

void emitHeader(std::ostream& out, const Options& opts) {
  out << "default rel\n\n";

  out << "extern putchar\n"
         "extern getchar\n"
         "extern fflush\n";
  if (opts.boundsCheck || opts.dynamicTape) {
    out << "extern puts\n"
           "extern exit\n";
  }
  if (opts.dynamicTape) {
    out << "extern calloc\n"
           "extern realloc\n"
           "extern memset\n";
  }
  out << '\n';

  out << "section .bss\n";
  if (opts.dynamicTape) {
    out << "tape_ptr:  resq 1\n"
           "tape_size: resq 1\n";
  } else {
    out << "tape:  " << reserveDirective(opts.cellBits) << ' ' << opts.tapeSize << '\n';
  }
  out << '\n';

  if (opts.boundsCheck || opts.dynamicTape) {
    out << "section .rdata\n";
    if (opts.boundsCheck) out << "oob_msg: db \"tw: error: tape pointer out of bounds\", 0\n";
    if (opts.dynamicTape) out << "alloc_msg: db \"tw: error: out of memory\", 0\n";
  }
}

void emitPrologue(std::ostream& out, const Options& opts) {
  out << "section .text\n"
         "global main\n"
         "main:\n"
         "push rbx\n"
         "sub rsp, 32\n";
  if (opts.dynamicTape) {
    out << "mov ecx, " << opts.tapeSize << "\n"
           "mov edx, " << (opts.cellBits / 8) << "\n"
           "call calloc\n"
           "cmp rax, 0\n"
           "je alloc_error\n"
           "mov [tape_ptr], rax\n"
           "mov rbx, rax\n"
           "mov rax, " << (long long)opts.tapeSize * (opts.cellBits / 8) << "\n"
           "mov [tape_size], rax\n";
  } else {
    out << "lea rbx, [tape]\n";
  }
}

void emitRangeCheck(std::ostream& out, const Options& opts) {
  if (opts.dynamicTape) {
    out << "cmp rbx, [tape_ptr]\n"
           "jb bounds_error\n";
  } else {
    out << "lea rax, [tape]\n"
           "mov rcx, rbx\n"
           "sub rcx, rax\n"
           "cmp rcx, " << (long long)opts.tapeSize * (opts.cellBits / 8) << "\n"
           "jae bounds_error\n";
  }
}

void emitEpilogue(std::ostream& out){
  out << "xor eax, eax\n"
         "add rsp, 32\n"
         "pop rbx\n"
         "ret\n";
}

void emitBoundsError(std::ostream& out){
  out << "bounds_error:\n"
         "lea rcx, [oob_msg]\n"
         "call puts\n"
         "mov ecx, 1\n"
         "call exit\n";
}

void emitAllocError(std::ostream& out){
  out << "alloc_error:\n"
         "lea rcx, [alloc_msg]\n"
         "call puts\n"
         "mov ecx, 1\n"
         "call exit\n";
}

void emitGrowTape(std::ostream& out, const Options& opts){
  out << "grow_tape:\n"
         "push rsi\n"
         "push rdi\n"
         "sub rsp, 40\n"
         "mov rsi, rbx\n"
         "sub rsi, [tape_ptr]\n"
         "mov rdi, [tape_size]\n"
         "lea rdx, [rdi*2]\n"
         "lea rax, [rsi + " << opts.cellBits / 8 << "]\n"
         "cmp rdx, rax\n"
         "cmovb rdx, rax\n"
         "mov [tape_size], rdx\n"
         "mov rcx, [tape_ptr]\n"
         "call realloc\n"
         "cmp rax, 0\n"
         "je alloc_error\n"
         "mov [tape_ptr], rax\n"
         "lea rcx, [rax + rdi]\n"
         "xor edx, edx\n"
         "mov r8, [tape_size]\n"
         "sub r8, rdi\n"
         "call memset\n"
         "mov rbx, [tape_ptr]\n"
         "add rbx, rsi\n"
         "add rsp, 40\n"
         "pop rdi\n"
         "pop rsi\n"
         "ret\n";
}

void codegen(std::ostream& out, const std::vector<Token>& code, const Options& opts) {
  std::string size = sizeDirective(opts.cellBits);
  std::string reg  = raxDirective(opts.cellBits);

  emitHeader(out, opts);
  emitPrologue(out, opts);

  for (int i = 0; i < code.size(); i++) {
    switch (code[i].kind) {
      case Kind::right:
        out << "add rbx, " << code[i].count * (opts.cellBits / 8) << '\n';
        if (opts.dynamicTape){
          out << "mov rax, rbx\n"
                 "sub rax, [tape_ptr]\n"
                 "cmp rax, [tape_size]\n"
                 "jb no_grow_" << i << "\n"
                 "call grow_tape\n"
                 "no_grow_" << i << ":\n";
        }
        if (opts.boundsCheck && !opts.dynamicTape) emitRangeCheck(out, opts);
        break;
      case Kind::left:
        out << "sub rbx, " << code[i].count * (opts.cellBits / 8) << '\n';
        if (opts.boundsCheck) emitRangeCheck(out, opts);
        break;
      case Kind::inc:
        out << "add " << size << " [rbx], " << code[i].count % (1LL << opts.cellBits) << '\n';
        break;
      case Kind::dec:
        out << "sub " << size << " [rbx], " << code[i].count % (1LL << opts.cellBits) << '\n';
        break;
      case Kind::out:
        out << ( opts.cellBits == 32 ? "mov" : "movzx" ) << " ecx, " << size << " [rbx]\n"
               "call putchar\n";
        break;
      case Kind::in:
        out << "xor ecx, ecx\n"
               "call fflush\n"
               "call getchar\n";
        switch (opts.eof) {
          case Eof::Unchanged:
            out << "cmp eax, -1\n"
                   "je in_skip_" << i << "\n"
                   "mov " << size << " [rbx], " << reg << "\n"
                   "in_skip_" << i << ":\n";
            break;
          case Eof::Zero:
            out << "cmp eax, -1\n"
                   "jne in_ok_" << i << "\n"
                   "xor eax, eax\n"
                   "in_ok_" << i << ":\n"
                   "mov " << size << " [rbx], " << reg << "\n";
            break;
          case Eof::MinusOne:
            out << "mov " << size << " [rbx], " << reg << "\n";
            break;
        }
        break;
      case Kind::start:
        out << "cmp " << size << " [rbx], 0\n"
               "je End" << i << "\n"
               "Start" << i << ":\n";
        break;
      case Kind::end:
        out << "cmp " << size << " [rbx], 0\n"
               "jne Start" << code[i].partner << "\n"
               "End" << code[i].partner << ":\n";
        break;
      default:
        break;
    }
  }

  emitEpilogue(out);
  if (opts.dynamicTape) {
    emitGrowTape(out, opts);
    emitAllocError(out);
  }
  if (opts.boundsCheck) emitBoundsError(out);
}

int main(int argc, char* argv[]) {
  auto opts = parseArgs(argc, argv);
  if (!opts) {
    std::cerr << "tw: error: " << opts.error() << '\n';
    return 1;
  }
  switch (opts->action) {
    case Action::help:      help();     return 0;
    case Action::version:   version();  return 0;
    case Action::compile:   break;
  }

  if (opts->inputFile != "-" && !opts->inputFile.ends_with(".bf") && !opts->inputFile.ends_with(".b")) {
    std::cerr << "tw: warning: '" << opts->inputFile << "' does not have a '.bf' or '.b' extension" << std::endl;
  }

  std::string code;
  std::string path = opts->inputFile;
  std::string displayName = (path == "-") ? "<stdin>" : path;

  if (path != "-") {
    std::error_code file_error;

    if (!fs::exists(path, file_error)) {
      std::cerr << "tw: error: cannot open '" << path << "': no such file\n";
      return 1;
    }

    if (fs::is_directory(path, file_error)) {
      std::cerr << "tw: error: '" << path << "' is a directory\n";
      return 1;
    }

    try {
      code = readFile(path);
    } catch (const std::exception&) {
      std::cerr << "tw: error: cannot open '" << path << "'\n";
      return 1;
    }
  } else {
    code = std::string(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
  }

  std::vector<Token> tokens = scan(code);

  std::vector<Error> errors = parse(tokens);
  if (!errors.empty()) {
    for (int i = 0; i < errors.size(); i++) {
      compileError(displayName, errors[i].line, errors[i].col, errors[i].msg);
    }
    return 1;
  }

  if (opts->optlevel == 1) {
    tokens = optimize(tokens);
    parse(tokens);
  }

  std::ostringstream oss;
  codegen(oss, tokens, *opts);

  std::string stem = (path == "-") ? "a" : fs::path(path).stem().string();
  const std::string& out = opts->outputFile;

  std::string asmFile = (opts->stop == Stage::codegen && !out.empty()) ? out : stem + ".s";
  std::string objFile = (opts->stop == Stage::assembler && !out.empty()) ? out : stem + ".obj";
  std::string exeFile = (opts->stop == Stage::linker && !out.empty()) ? out : "a.exe";

  return 0;
}