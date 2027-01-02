// Lites compiler: lexer -> parser -> AST -> type checker -> x86-64 code.
#include "compiler.h"
#include "vm_bytecode.h"
#include "simple_syntax.h"
#include "builtins.h"
#include "userlibs.h"
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <algorithm>
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace fs = std::filesystem;

namespace {
struct Builtin { const char* name; const char* sym; const char* args; char ret; };
#define X(n, f, a, r) {n, #f, a, r},
const Builtin BI[] = { BUILTINS(X) };
#undef X
using BuiltinCandidates = std::map<std::string, std::vector<int>>;
static const BuiltinCandidates& builtinCandidates() {
    static const BuiltinCandidates candidates = [] {
        BuiltinCandidates out;
        for (int i = 0; i < (int)(sizeof BI / sizeof *BI); ++i) {
            if (BI[i].name[0]) out[BI[i].name].push_back(i);
        }
        return out;
    }();
    return candidates;
}
static int rtIndex(const char* sym) {
    static const std::map<std::string, int> indices = [] {
        std::map<std::string, int> out;
        for (int i = 0; i < (int)(sizeof BI / sizeof *BI); ++i) out.emplace(BI[i].sym, i);
        return out;
    }();
    const auto it = indices.find(sym);
    if (it == indices.end()) throw std::runtime_error(std::string("internal builtin is not registered: ") + sym);
    return it->second;
}

static fs::path selfExeDir() {
#ifdef _WIN32
    char p[4096] = {};
    GetModuleFileNameA(0, p, sizeof p - 1);
    return fs::path(p).parent_path();
#else
    char p[4096] = {};
    ssize_t n = readlink("/proc/self/exe", p, sizeof p - 1);
    if (n <= 0) return fs::current_path();
    p[n] = 0;
    return fs::path(p).parent_path();
#endif
}

static std::string resolveModule(const std::string& mod, const std::string& fromFile) {
    std::string modPath = mod;                              // my.tools -> my/tools
    for (char& c : modPath) if (c == '.') c = '/';
    std::string last = fs::path(modPath).filename().string();
    for (const fs::path& libs : {fs::path(fromFile).parent_path() / "libs", userLibs(), selfExeDir() / "libs"}) {
        std::error_code ec;
        for (const fs::path& cand : {libs / modPath / "lib.li", libs / modPath / (last + ".li"), libs / (modPath + ".li"),
                                     libs / modPath / "init.li", libs / (modPath + ".dll"), libs / (modPath + ".so")})
            if (fs::is_regular_file(cand, ec)) return fs::weakly_canonical(cand, ec).string();
    }
    return (userLibs() / modPath / "lib.li").string();
}

std::vector<std::string> FILES;
const std::map<std::string, std::string>* OVERLAY = nullptr;
[[noreturn]] void err(int file, int line, const std::string& m) {
    throw std::runtime_error(FILES[file] + ":" + std::to_string(line) + ": error: " + m);
}
const char* typeName(char t) {
    switch (t) { case 'n': return "number"; case 'b': return "bool"; case 's': return "text"; case 'i': return "image"; case 'p': return "color"; case 'l': return "list"; case 'm': return "map"; default: return "nothing"; }
}

// ---------- lexer ----------
struct Tok { int kind; std::string s; double num; int line; };   // kind: 0 end, 1 name, 2 number, 3 text, 4 symbol
std::vector<Tok> lex(const std::string& src, int file) {
    std::vector<Tok> out; int line = 1; size_t i = 0;
    if (src.compare(0, 3, "\xEF\xBB\xBF") == 0) i = 3;
    while (i < src.size()) {
        unsigned char c = src[i];
        if (c == '\n') { line++; i++; }
        else if (isspace(c)) i++;
        else if (src.compare(i, 2, "//") == 0) { while (i < src.size() && src[i] != '\n') i++; }
        else if (isalpha(c) || c == '_') {
            size_t j = i; while (i < src.size() && (isalnum((unsigned char)src[i]) || src[i] == '_')) i++;
            out.push_back({1, src.substr(j, i - j), 0, line});
        } else if (isdigit(c)) {
            size_t j = i; while (i < src.size() && isdigit((unsigned char)src[i])) i++;
            if (i + 1 < src.size() && src[i] == '.' && isdigit((unsigned char)src[i + 1])) { i++; while (i < src.size() && isdigit((unsigned char)src[i])) i++; }
            out.push_back({2, src.substr(j, i - j), std::stod(src.substr(j, i - j)), line});
        } else if (c == '"') {
            std::string s; i++;
            while (i < src.size() && src[i] != '"' && src[i] != '\n') {
                if (src[i] == '\\' && i + 1 < src.size()) { char e = src[++i]; s += e == 'n' ? '\n' : e == 't' ? '\t' : e; i++; }
                else s += src[i++];
            }
            if (i >= src.size() || src[i] != '"') err(file, line, "this text is missing its closing quote");
            i++; out.push_back({3, s, 0, line});
        } else {
            std::string two = src.substr(i, 2);
            if (two == "==" || two == "!=" || two == ">=" || two == "<=" || two == "+=" || two == "-=") { out.push_back({4, two, 0, line}); i += 2; }
            else if (strchr(";(){},.=<>+-*/%", c)) { out.push_back({4, std::string(1, c), 0, line}); i++; }
            else err(file, line, std::string("unexpected character '") + (char)c + "'");
        }
    }
    out.push_back({0, "end of file", 0, line});
    return out;
}

// ---------- AST ----------
struct Node;
using P = std::unique_ptr<Node>;
struct Node {
    std::string k, s;          // kind, name/operator
    double num = 0;
    char type = 0, decl = 0;   // checked type, declared type
    int line = 0, file = 0, field = -1, slot = -1, bi = -1;
    bool local = false;
    std::vector<P> kids;
};
struct Func { std::string name; std::vector<P> params; P body; char ret = 0; int state = 0, nlocals = 0, line = 0, file = 0; size_t offset = 0; };

// ---------- parser ----------
struct Parser {
    std::vector<Tok> t; size_t i = 0; int file;
    std::map<std::string, Func>& funcs;
    std::set<std::string>& used;
    std::vector<Plugin>& pendingPlugins;
    int depth = 0;
    std::map<std::string, double> enumValues;
    Parser(std::map<std::string, Func>& f, std::set<std::string>& u, std::vector<Plugin>& pl) : file(0), funcs(f), used(u), pendingPlugins(pl) {}
    const Tok& cur() { return t[i]; }
    bool is(const char* s, int ahead = 0) { const Tok& k = t[std::min(i + ahead, t.size() - 1)]; return (k.kind == 1 || k.kind == 4) && k.s == s; }
    bool eat(const char* s) { if (is(s)) { i++; return true; } return false; }
    void need(const char* s) {
        if (eat(s)) return;
        int line = (std::string(s) == ";" && i) ? t[i - 1].line : cur().line;
        err(file, line, std::string("expected '") + s + "' " + (std::string(s) == ";" ? "at the end of this statement" : "before '" + cur().s + "'"));
    }
    std::string name() { if (cur().kind != 1) err(file, cur().line, "expected a name, found '" + cur().s + "'"); return t[i++].s; }
    P node(const std::string& k, int line = 0) { P n(new Node); n->k = k; n->line = line ? line : cur().line; n->file = file; return n; }
    struct Deep { Parser& p; Deep(Parser& p) : p(p) { if (++p.depth > 500) err(p.file, p.cur().line, "code is nested too deeply"); } ~Deep() { p.depth--; } };

    // after "var": .name  |  .number.name  |  .name.field
    P variable() {
        P v = node("var", t[i - 1].line);
        if (!eat(".")) err(file, v->line, "every variable must be written as var.name");
        std::string a = name();
        if ((a == "number" || a == "text" || a == "bool" || a == "list" || a == "map") && is(".")) {
            i++; v->decl = a == "number" ? 'n' : a == "text" ? 's' : a == "bool" ? 'b' : a == "list" ? 'l' : 'm'; a = name();
        }
        v->s = a;
        if (eat(".")) {
            std::string f = name();
            v->field = f == "red" ? 0 : f == "green" ? 1 : f == "blue" ? 2 : f == "alpha" ? 3 : -1;
            if (v->field < 0) err(file, v->line, "unknown field '." + f + "' (colors have red, green, blue, alpha)");
        }
        return v;
    }
    std::vector<P> args() {
        std::vector<P> a; need("(");
        if (!eat(")")) { do a.push_back(expr()); while (eat(",")); need(")"); }
        return a;
    }
    P primary() {
        Deep d(*this);
        const Tok k = cur();
        if (k.kind == 2) { i++; P n = node("num", k.line); n->num = k.num; return n; }
        if (k.kind == 3) { i++; P n = node("str", k.line); n->s = k.s; return n; }
        if (eat("(")) { P e = expr(); need(")"); return e; }
        if (eat("true") || eat("false")) { P n = node("bool", k.line); n->num = k.s == "true"; return n; }
        if (eat("var")) return variable();
        if (eat("fn")) { need("."); P c = node("call", k.line); c->s = name(); c->kids = args(); return c; }
        if (k.kind == 1) {
            i++; std::string full = k.s;
            while (eat(".")) full += "." + name();
            static const std::map<std::string, uint32_t> colors = {{"color.black", 0xff000000u}, {"color.white", 0xffffffffu}, {"color.red", 0xff0000ffu},
                {"color.green", 0xff00ff00u}, {"color.blue", 0xffff0000u}, {"color.yellow", 0xff00ffffu}, {"color.gray", 0xff808080u}, {"color.transparent", 0}};
            if (colors.count(full)) { P n = node("color", k.line); n->num = colors.at(full); return n; }
            auto enumValue = enumValues.find(full);
            if (enumValue != enumValues.end()) { P n = node("num", k.line); n->num = enumValue->second; return n; }
            bool unqualifiedBuiltin = false;
            if (full.find('.') == std::string::npos) {
                unqualifiedBuiltin = builtinCandidates().find(full) != builtinCandidates().end();
                if (!unqualifiedBuiltin && is("(")) {
                    P c = node("call", k.line); c->s = full; c->kids = args(); return c;
                }
            }
            if (!is("(")) {
                if (full.find('.') == std::string::npos) err(file, k.line, "'" + full + "' is not known. Variables need the var. prefix: var." + full);
                err(file, k.line, "expected '(' after " + full);
            }
            P c = node("lib", k.line); c->s = full; c->kids = args(); return c;
        }
        err(file, k.line, "expected a value, found '" + k.s + "'");
    }
    P unary() {
        Deep d(*this); int line = cur().line;
        if (eat("-")) { P n = node("neg", line); n->kids.push_back(unary()); return n; }
        if (eat("not")) { P n = node("not", line); n->kids.push_back(binary(3)); return n; }
        return primary();
    }
    P binary(int level) {
        static const std::vector<std::vector<const char*>> ops = {{"or"}, {"and"}, {"==", "!="}, {">=", "<=", ">", "<"}, {"+", "-"}, {"*", "/", "%"}};
        if (level >= (int)ops.size()) return unary();
        P left = binary(level + 1);
        int chain = 0;
        for (;;) {
            const char* found = nullptr;
            for (const char* o : ops[level]) if (is(o)) found = o;
            if (!found) return left;
            if (++chain > 2000) err(file, cur().line, "this expression is too long; split it into several variables");
            P n = node("bin"); n->s = found; i++;
            n->kids.push_back(std::move(left)); n->kids.push_back(binary(level + 1));
            left = std::move(n);
        }
    }
    P expr() { return binary(0); }
    bool constantDefault(const Node& value) const {
        if (value.k == "num" || value.k == "bool" || value.k == "str" || value.k == "color") return true;
        if (value.k == "neg" || value.k == "not") return value.kids.size() == 1 && constantDefault(*value.kids[0]);
        if (value.k == "bin") return value.kids.size() == 2 && constantDefault(*value.kids[0]) && constantDefault(*value.kids[1]);
        return false;
    }
    P block() {
        Deep d(*this);
        P b = node("block"); need("{");
        while (!eat("}")) { if (cur().kind == 0) err(file, cur().line, "missing '}'"); b->kids.push_back(statement()); }
        return b;
    }
    P whenRest(int line) {       // after "when": cond do stmts [else do stmts | else when ...] }
        Deep d(*this);
        P n = node("if", line); n->kids.push_back(expr()); need("do");
        P yes = node("block");
        while (!is("else") && !is("}")) { if (cur().kind == 0) err(file, line, "this {when ...} is missing its closing '}'"); yes->kids.push_back(statement()); }
        n->kids.push_back(std::move(yes));
        if (eat("else")) {
            if (eat("when")) { P b = node("block"); b->kids.push_back(whenRest(line)); n->kids.push_back(std::move(b)); return n; }
            need("do");
            P no = node("block");
            while (!eat("}")) { if (cur().kind == 0) err(file, line, "this {when ...} is missing its closing '}'"); no->kids.push_back(statement()); }
            n->kids.push_back(std::move(no));
        } else need("}");
        return n;
    }
    P ifStmt(int line) {
        Deep d(*this);
        P n = node("if", line); need("("); n->kids.push_back(expr()); need(")"); n->kids.push_back(block());
        if (eat("else")) {
            if (is("if")) { int l = cur().line; i++; P b = node("block"); b->kids.push_back(ifStmt(l)); n->kids.push_back(std::move(b)); }
            else n->kids.push_back(block());
        }
        return n;
    }
    P statement() {
        int line = cur().line;
        if (is("{")) { if (is("when", 1)) { i += 2; return whenRest(line); } return block(); }
        if (eat("if")) return ifStmt(line);
        if (eat("loop")) {
            need("."); std::string kind = name();
            if (kind == "times") { P n = node("times", line); need("="); n->kids.push_back(expr()); n->kids.push_back(block()); return n; }
            if (kind == "while") { P n = node("while", line); need("("); n->kids.push_back(expr()); need(")"); n->kids.push_back(block()); return n; }
            if (kind == "game") { P n = node("game", line); n->kids.push_back(block()); return n; }
            if (kind == "each") {
                P n = node("each", line); need("("); need("var"); n->kids.push_back(variable()); need("in"); need("range"); need("(");
                n->kids.push_back(expr()); need(","); n->kids.push_back(expr()); need(")"); need(")"); n->kids.push_back(block()); return n;
            }
            err(file, line, "loop." + kind + " is not available in this version of Lites");
        }
        if (eat("return")) { P n = node("return", line); if (!is(";")) n->kids.push_back(expr()); need(";"); return n; }
        if (eat("break")) { need(";"); return node("break", line); }
        if (eat("continue")) { need(";"); return node("continue", line); }
        if (is("fn") && is(".", 1) && is("(", 3)) {
            size_t j = i + 3; int open = 0;
            do { if (t[j].s == "(" && t[j].kind == 4) open++; if (t[j].s == ")" && t[j].kind == 4) open--; j++; } while (open && t[j].kind);
            if (t[j].kind == 4 && t[j].s == "{") err(file, line, "functions can only be defined at the top level of a file");
        }
        if (eat("var")) {
            P v = variable();
            std::string op = cur().s;
            if (op != "=" && op != "+=" && op != "-=") err(file, line, "expected '=' after var." + v->s);
            i++;
            P n = node("assign", line); n->s = op; n->kids.push_back(std::move(v)); n->kids.push_back(expr()); need(";"); return n;
        }
        P e = expr();
        if (e->k != "call" && e->k != "lib") err(file, line, "this line does nothing");
        need(";");
        P n = node("expr", line); n->kids.push_back(std::move(e)); return n;
    }
    bool isFunctionDef() {
        if (!(is("fn") && is(".", 1) && is("(", 3))) return false;
        size_t j = i + 3; int open = 0;
        do { if (t[j].kind == 4 && t[j].s == "(") open++; if (t[j].kind == 4 && t[j].s == ")") open--; j++; } while (open && t[j].kind);
        return t[j].kind == 4 && t[j].s == "{";
    }
    void parseFile(const std::string& path, Node& main) {
        std::string src; bool fromEditor = false;
        if (OVERLAY) {
            std::error_code ec;
            auto it = OVERLAY->find(fs::weakly_canonical(path, ec).string());
            if (it != OVERLAY->end()) { src = it->second; fromEditor = true; }
        }
        if (!fromEditor) {
            FILE* f = fopen(path.c_str(), "rb");
            if (!f) throw std::runtime_error("error: cannot open " + path);
            char buf[4096]; size_t n;
            while ((n = fread(buf, 1, sizeof buf, f))) src.append(buf, n);
            fclose(f);
        }
        src = lites::normalizeSimpleSyntax(src);
        file = (int)FILES.size(); FILES.push_back(fs::path(path).filename().string());
        used.insert(fs::weakly_canonical(path).string());
        t = lex(src, file); i = 0;
        while (cur().kind) {
            if (eat("enum")) {
                const int enumLine = t[i - 1].line;
                const std::string enumName = name();
                need("{");
                int64_t nextValue = 0;
                while (!eat("}")) {
                    if (cur().kind == 0) err(file, enumLine, "this enum is missing its closing '}'");
                    const int memberLine = cur().line;
                    const std::string member = name();
                    int64_t value = nextValue;
                    if (eat("=")) {
                        bool negative = eat("-");
                        if (cur().kind != 2) err(file, memberLine, "enum values must be whole numbers");
                        const double raw = t[i++].num * (negative ? -1.0 : 1.0);
                        if (!std::isfinite(raw) || std::floor(raw) != raw ||
                            raw < -9007199254740991.0 || raw > 9007199254740991.0)
                            err(file, memberLine, "enum values must be exact whole numbers");
                        value = (int64_t)raw;
                    }
                    need(";");
                    const std::string fullName = enumName + "." + member;
                    if (enumValues.count(fullName)) err(file, memberLine, "enum value " + fullName + " is defined twice");
                    enumValues.emplace(fullName, (double)value);
                    if (value == 9007199254740991LL) nextValue = value;
                    else nextValue = value + 1;
                }
            } else if (eat("use")) {
                int line = cur().line;
                std::string next;
                if (cur().kind == 3) {
                    next = (fs::path(path).parent_path() / cur().s).string();
                    i++; need(";");
                } else if (cur().kind == 1) {
                    std::string mod = cur().s; i++;
                    while (eat(".")) mod += "." + name();
                    need(";");
                    next = resolveModule(mod, path);
                } else {
                    err(file, line, "use needs a file name in quotes or a library name: use \"player.li\"; or use mathlib;");
                }
                if (!fs::exists(next)) err(file, line, "cannot find library/module: " + next + " (try: lites install NAME)");
                std::string ext = fs::path(next).extension().string();
                for (auto& c : ext) c = (char)tolower((unsigned char)c);
                if (ext == ".dll" || ext == ".so" || ext == ".dylib") {
                    err(file, line, "native library '" + next + "' is a C++ DLL. Declare it with: plugin \"" + fs::path(next).filename().string() + "\" { fn.number name(var.number.x) = \"symbol\"; }");
                }
                std::string canon = fs::weakly_canonical(next).string();
                if (!used.count(canon)) {
                    auto st = std::move(t); size_t si = i; int sf = file;
                    parseFile(next, main);
                    t = std::move(st); i = si; file = sf;
                }
            } else if (is("plugin")) {
                int line = cur().line; i++;
                if (cur().kind != 3) err(file, line, "plugin needs a library file name in quotes: plugin \"mylib.dll\" { ... }");
                std::string lib = cur().s; i++; need("{");
                {                                       // beside this file first, then libs next to lites.exe
                    fs::path lp(lib);
#ifdef _WIN32
                    if (!lp.has_extension()) lp += ".dll";
#else
                    if (!lp.has_extension()) lp += ".so";
#endif
                    std::error_code ec; bool found = false;
                    for (const fs::path& cand : {fs::path(path).parent_path() / lp, selfExeDir() / "libs" / lp})
                        if (fs::is_regular_file(cand, ec)) { lib = fs::weakly_canonical(cand, ec).string(); found = true; break; }
                    if (!found) err(file, line, "cannot find the native library " + lp.string());
                }
                Plugin pl; pl.lib = lib;
                while (!eat("}")) {
                    if (cur().kind == 0) err(file, line, "this plugin block is missing its closing '}'");
                    if (!eat("fn")) err(file, cur().line, "expected fn inside a plugin block");
                    need(".");
                    std::string rt = name();
                    char ret = rt == "number" ? 'n' : rt == "text" ? 's' : rt == "bool" ? 'b' : rt == "image" ? 'i' : rt == "color" ? 'p' : rt == "none" || rt == "void" ? 'v' : 0;
                    if (!ret) err(file, cur().line, "plugin return type must be number, text, bool, image, color, or none");
                    PluginFunc pf; pf.ret = ret;
                    // dotted name
                    pf.name = name();
                    while (eat(".")) pf.name += "." + name();
                    need("(");
                    if (!eat(")")) {
                        do {
                            need("var"); need(".");
                            std::string at = name();
                            char atc = at == "number" ? 'n' : at == "text" ? 's' : at == "bool" ? 'b' : at == "image" ? 'i' : at == "color" ? 'p' : 0;
                            if (!atc) err(file, cur().line, "plugin parameter type must be number, text, bool, image, or color");
                            pf.args += atc;
                            need("."); name(); // parameter name (kept for readability)
                        } while (eat(","));
                        need(")");
                    }
                    need("=");
                    if (cur().kind != 3) err(file, cur().line, "expected the C symbol name in quotes after '='");
                    pf.symbol = cur().s; i++; need(";");
                    // avoid duplicates
                    for (auto& ex : pl.funcs) if (ex.name == pf.name) err(file, line, "plugin function " + pf.name + " is declared twice");
                    pl.funcs.push_back(std::move(pf));
                }
                pendingPlugins.push_back(std::move(pl));
            } else if (isFunctionDef()) {
                Func fn; fn.line = cur().line; fn.file = file; i += 2; fn.name = name(); need("(");
                if (!eat(")")) {
                    bool sawDefault = false;
                    do {
                        need("var");
                        P parameter = variable();
                        if (eat("=")) {
                            sawDefault = true;
                            P defaultValue = expr();
                            if (!constantDefault(*defaultValue))
                                err(file, defaultValue->line, "default parameters must use literal or constant expressions");
                            parameter->kids.push_back(std::move(defaultValue));
                        } else if (sawDefault) {
                            err(file, cur().line, "parameters without defaults must come before default parameters");
                        }
                        fn.params.push_back(std::move(parameter));
                    } while (eat(","));
                    need(")");
                }
                fn.body = block();
                if (funcs.count(fn.name)) err(file, fn.line, "fn." + fn.name + " is defined twice");
                funcs[fn.name] = std::move(fn);
            } else main.kids.push_back(statement());
        }
    }
};

static bool givesValue(const Node& s) {
    if (s.k == "return") return !s.kids.empty();
    for (auto& c : s.kids) if (givesValue(*c)) return true;
    return false;
}

// ---------- type checker ----------
struct Var { char type; int slot; };
struct Checker {
    std::map<std::string, Func>& funcs;
    std::map<std::string, Var> globals;
    std::map<std::string, Var>* locals = nullptr;
    Func* fn = nullptr;
    int nglobals = 2, loops = 0;       // slot 0: current line, slot 1: call depth
    bool usesWindow = false;
    std::vector<std::string> strings;
    std::vector<Plugin> plugins;
    std::map<std::string, int> stringSlots;
    std::map<std::string, std::map<std::string, Var>> localsOf;   // for the debugger
    int internString(const std::string& value) {
        auto found = stringSlots.find(value);
        if (found != stringSlots.end()) return found->second;
        const int slot = (int)strings.size();
        strings.push_back(value);
        stringSlots.emplace(value, slot);
        return slot;
    }

    int hidden() { return fn ? fn->nlocals++ : nglobals++; }
    Var* find(const std::string& n) {
        if (locals) { auto it = locals->find(n); if (it != locals->end()) return &it->second; }
        auto it = globals.find(n); return it == globals.end() ? nullptr : &it->second;
    }
    void place(Node& v, Var& x) { v.slot = x.slot; v.local = locals && locals->count(v.s) && &(*locals)[v.s] == &x; }
    void want(Node& e, char t, const std::string& what) {
        char got = value(e);
        if (got != t) err(e.file, e.line, what + " needs a " + typeName(t) + ", but this is a " + typeName(got));
    }
    char value(Node& e) { char t = expr(e); if (t == 'v') err(e.file, e.line, "this call does not give back a value"); return t; }
    int pluginIndex(const PluginFunc& f) {
        for (size_t i = 0; i < plugins.size(); i++) if (plugins[i].lib == "__pending__" || plugins[i].lib.empty()) {}
        // ensure there's at least one plugin container by lib at call sites (filled by parser)
        return 0;
    }
    void function(Func& f) {
        if (f.state) return;
        f.state = 1;
        auto* savedLocals = locals; Func* savedFn = fn; int savedLoops = loops;
        std::map<std::string, Var> mine; locals = &mine; fn = &f; loops = 0;
        for (auto& p : f.params) {
            if (mine.count(p->s)) err(p->file, p->line, "two parameters are named var." + p->s);
            char parameterType = p->decl ? p->decl : 'n';
            if (!p->kids.empty()) {
                const char defaultType = value(*p->kids[0]);
                if (p->decl && p->decl != defaultType)
                    err(p->file, p->line, "default value for var." + p->s + " needs a " + typeName(p->decl) + ", but is a " + typeName(defaultType));
                if (!p->decl) parameterType = defaultType;
            }
            p->type = parameterType;
            mine[p->s] = {p->type, f.nlocals++};
        }
        if (!givesValue(*f.body)) f.ret = 'v';   // known up front, so recursion checks correctly
        stmt(*f.body);
        localsOf[f.name] = mine;
        if (!f.ret) f.ret = 'v';
        f.state = 2; locals = savedLocals; fn = savedFn; loops = savedLoops;
    }
    char expr(Node& e) {
        if (e.k == "num") return e.type = 'n';
        if (e.k == "bool") return e.type = 'b';
        if (e.k == "color") return e.type = 'p';
        if (e.k == "str") { e.slot = internString(e.s); return e.type = 's'; }
        if (e.k == "var") {
            Var* v = find(e.s);
            if (!v) err(e.file, e.line, "var." + e.s + " is used before it is given a value");
            if (e.decl && e.decl != v->type) err(e.file, e.line, "var." + e.s + " is a " + typeName(v->type));
            place(e, *v);
            if (e.field >= 0) { if (v->type != 'p') err(e.file, e.line, "var." + e.s + " is not a color, so it has no channels"); return e.type = 'n'; }
            return e.type = v->type;
        }
        if (e.k == "neg") {
            want(*e.kids[0], 'n', "'-'");
            if (e.kids[0]->k == "num") { e.k = "num"; e.num = -e.kids[0]->num; e.kids.clear(); }
            return e.type = 'n';
        }
        if (e.k == "not") {
            want(*e.kids[0], 'b', "'not'");
            if (e.kids[0]->k == "bool") { e.k = "bool"; e.num = e.kids[0]->num == 0 ? 1.0 : 0.0; e.kids.clear(); }
            return e.type = 'b';
        }
        if (e.k == "bin") {
            char a = value(*e.kids[0]), b = value(*e.kids[1]); const std::string& o = e.s;
            auto bad = [&]() { err(e.file, e.line, "'" + o + "' cannot be used between a " + typeName(a) + " and a " + typeName(b)); };
            if (o == "and" || o == "or") {
                if (a != 'b' || b != 'b') bad();
                if (e.kids[0]->k == "bool" && e.kids[1]->k == "bool") {
                    e.num = (o == "and") ? ((e.kids[0]->num != 0 && e.kids[1]->num != 0) ? 1.0 : 0.0)
                                         : ((e.kids[0]->num != 0 || e.kids[1]->num != 0) ? 1.0 : 0.0);
                    e.k = "bool"; e.kids.clear();
                }
                return e.type = 'b';
            }
            if (o == "==" || o == "!=") {
                if (a != b) bad();
                if (e.kids[0]->k == "str" && e.kids[1]->k == "str") {
                    bool same = e.kids[0]->s == e.kids[1]->s;
                    e.k = "bool"; e.num = (o == "==" ? same : !same) ? 1.0 : 0.0; e.kids.clear();
                } else if (e.kids[0]->k == "num" && e.kids[1]->k == "num") {
                    bool same = e.kids[0]->num == e.kids[1]->num;
                    e.k = "bool"; e.num = (o == "==" ? same : !same) ? 1.0 : 0.0; e.kids.clear();
                } else if (e.kids[0]->k == "bool" && e.kids[1]->k == "bool") {
                    bool same = e.kids[0]->num == e.kids[1]->num;
                    e.k = "bool"; e.num = (o == "==" ? same : !same) ? 1.0 : 0.0; e.kids.clear();
                }
                return e.type = 'b';
            }
            if (o == "+" && (a == 's' || b == 's')) {
                if (e.kids[0]->k == "str" && e.kids[1]->k == "str") {
                    e.s = e.kids[0]->s + e.kids[1]->s; e.k = "str"; e.slot = internString(e.s); e.kids.clear();
                }
                return e.type = 's';
            }
            if (a != 'n' || b != 'n') bad();
            bool isCmp = (o == ">" || o == "<" || o == ">=" || o == "<=");
            if (e.kids[0]->k == "num" && e.kids[1]->k == "num") {
                double lv = e.kids[0]->num, rv = e.kids[1]->num;
                if (isCmp) {
                    bool r = o == ">" ? lv > rv : o == "<" ? lv < rv : o == ">=" ? lv >= rv : lv <= rv;
                    e.k = "bool"; e.num = r ? 1.0 : 0.0; e.kids.clear();
                    return e.type = 'b';
                }
                if (o == "+" || o == "-" || o == "*" || (o == "/" && rv != 0) || (o == "%" && rv != 0)) {
                    double r = o == "+" ? lv + rv : o == "-" ? lv - rv : o == "*" ? lv * rv : o == "/" ? lv / rv : std::fmod(lv, rv);
                    e.k = "num"; e.num = r; e.kids.clear();
                    return e.type = 'n';
                }
            }

            return e.type = isCmp ? 'b' : 'n';
        }
        if (e.k == "call") {
            auto it = funcs.find(e.s);
            if (it == funcs.end()) err(e.file, e.line, "there is no function fn." + e.s);
            Func& f = it->second;
            size_t required = f.params.size();
            while (required > 0 && !f.params[required - 1]->kids.empty()) --required;
            if (e.kids.size() < required || e.kids.size() > f.params.size())
                err(e.file, e.line, "fn." + e.s + " takes " + std::to_string(required) + " to " + std::to_string(f.params.size()) + " value(s)");
            function(f);
            for (size_t i = 0; i < e.kids.size(); i++) want(*e.kids[i], f.params[i]->type, "fn." + e.s);
            if (f.state == 1 && !f.ret) f.ret = 'n';       // recursion before any return: assume number
            return e.type = f.ret;
        }
        // library call
        if (e.s == "show.txt" || e.s == "show.text") {
            if (e.kids.size() != 1) err(e.file, e.line, "show.txt takes one value");
            value(*e.kids[0]); e.bi = -2; return e.type = 'v';
        }
        const auto builtinIt = builtinCandidates().find(e.s);
        bool known = builtinIt != builtinCandidates().end();
        if (known) {
            std::vector<char> actual;
            actual.reserve(e.kids.size());
            for (auto& argument : e.kids) actual.push_back(value(*argument));
            bool arityFound = false;
            int bestCandidate = -1;
            for (int i : builtinIt->second) {
                if (strlen(BI[i].args) != actual.size()) continue;
                arityFound = true;
                bool matches = true;
                for (size_t k = 0; k < actual.size(); ++k) {
                    if (actual[k] != BI[i].args[k]) { matches = false; break; }
                }
                if (matches) {
                    e.bi = i;
                    if (e.s == "window.create" || e.s == "canvas.present") usesWindow = true;
                    return e.type = BI[i].ret;
                }
                if (bestCandidate < 0) bestCandidate = i;
            }
            if (!arityFound) err(e.file, e.line, e.s + " does not accept " + std::to_string(e.kids.size()) + " value(s)");
            const int i = bestCandidate;
            for (size_t k = 0; k < actual.size(); ++k) {
                if (actual[k] != BI[i].args[k])
                    err(e.kids[k]->file, e.kids[k]->line,
                        e.s + " (value " + std::to_string(k + 1) + ") needs a " +
                        typeName(BI[i].args[k]) + ", but this is a " + typeName(actual[k]));
            }
        }
        // plugin call (resolved by parser into plugins list)
        for (size_t p = 0; p < plugins.size(); p++) {
            for (size_t f = 0; f < plugins[p].funcs.size(); f++) {
                const PluginFunc& pf = plugins[p].funcs[f];
                if (e.s != pf.name) continue;
                known = true;
                if (pf.args.size() != e.kids.size()) continue;
                for (size_t k = 0; k < e.kids.size(); k++) want(*e.kids[k], pf.args[k], e.s + " (value " + std::to_string(k + 1) + ")");
                e.bi = -100 - (int)p; // plugin index encoded; func index in slot
                e.slot = (int)f;
                return e.type = pf.ret;
            }
        }
        if (known) err(e.file, e.line, "no matching overload for " + e.s + " with " + std::to_string(e.kids.size()) + " value(s)");
        err(e.file, e.line, e.s + " is not available in this version of Lites (see docs/LANGUAGE.md for what is)");
    }
    void stmt(Node& s) {
        if (s.k == "block") { for (auto& c : s.kids) stmt(*c); return; }
        if (s.k == "expr") { expr(*s.kids[0]); return; }
        if (s.k == "assign") {
            Node& v = *s.kids[0]; char t = value(*s.kids[1]);
            Var* x = find(v.s);
            if (v.field >= 0) {
                if (!x || x->type != 'p') err(s.file, s.line, "var." + v.s + " is not a color");
                if (t != 'n') err(s.file, s.line, "a color channel needs a number");
                place(v, *x); v.type = 'p'; return;
            }
            if (s.s != "=") {
                if (!x) err(s.file, s.line, "var." + v.s + " is used before it is given a value");
                if (!(x->type == 'n' && t == 'n') && !(x->type == 's' && s.s == "+=")) err(s.file, s.line, "'" + s.s + "' cannot be used here");
            } else {
                if (!x) {
                    if (v.decl && v.decl != t) err(s.file, s.line, "var." + v.s + " is declared " + typeName(v.decl) + " but the value is a " + typeName(t));
                    if (locals) x = &((*locals)[v.s] = {t, fn->nlocals++});
                    else x = &(globals[v.s] = {t, nglobals++});
                }
                if (x->type != t || (v.decl && v.decl != t)) err(s.file, s.line, "var." + v.s + " is a " + typeName(x->type) + "; it cannot be given a " + typeName(v.decl && v.decl != t ? v.decl : t));
            }
            place(v, *x); v.type = x->type; return;
        }
        if (s.k == "if") { want(*s.kids[0], 'b', "a condition"); for (size_t i = 1; i < s.kids.size(); i++) stmt(*s.kids[i]); return; }
        if (s.k == "times") { want(*s.kids[0], 'n', "loop.times"); s.slot = hidden(); hidden(); s.local = fn; loops++; stmt(*s.kids[1]); loops--; return; }
        if (s.k == "while") { want(*s.kids[0], 'b', "loop.while"); loops++; stmt(*s.kids[1]); loops--; return; }
        if (s.k == "game") { usesWindow = true; loops++; stmt(*s.kids[0]); loops--; return; }
        if (s.k == "each") {
            want(*s.kids[1], 'n', "range"); want(*s.kids[2], 'n', "range");
            Node& v = *s.kids[0]; Var* x = find(v.s);
            if (!x) { if (locals) x = &((*locals)[v.s] = {'n', fn->nlocals++}); else x = &(globals[v.s] = {'n', nglobals++}); }
            if (x->type != 'n' || v.field >= 0) err(s.file, s.line, "the loop variable must be a number");
            place(v, *x);
            s.slot = hidden(); hidden(); s.local = fn;      // own counter and end value
            loops++; stmt(*s.kids[3]); loops--; return;
        }
        if (s.k == "break" || s.k == "continue") { if (!loops) err(s.file, s.line, s.k + " can only be used inside a loop"); return; }
        if (s.k == "return") {
            if (!fn) err(s.file, s.line, "return can only be used inside a function");
            char t = s.kids.empty() ? 'v' : value(*s.kids[0]);
            if (fn->ret && fn->ret != t) err(s.file, s.line, "fn." + fn->name + " returns both " + typeName(fn->ret) + " and " + typeName(t));
            fn->ret = t; return;
        }
    }
};

// Does every path through this statement end in return?
bool returns(const Node& s) {
    if (s.k == "return") return true;
    if (s.k == "block") { for (auto& c : s.kids) if (returns(*c)) return true; return false; }
    if (s.k == "if") return s.kids.size() == 3 && returns(*s.kids[1]) && returns(*s.kids[2]);
    return false;
}

// A function that only passes its own values on to another (a long name for a
// short one) is called directly, so aliases cost nothing at run time.
Func& resolveAlias(std::map<std::string, Func>& funcs, Func& start) {
    Func* f = &start;
    for (int hops = 0; hops < 16; hops++) {
        const Node* body = f->body.get();
        while (body && body->k == "block" && body->kids.size() == 1) body = body->kids[0].get();
        if (!body || body->k != "return" || body->kids.size() != 1) break;
        const Node& call = *body->kids[0];
        if (call.k != "call") break;
        auto it = funcs.find(call.s);
        if (it == funcs.end() || it->second.params.size() != f->params.size() || call.kids.size() != f->params.size()) break;
        bool same = true;
        for (size_t i = 0; i < f->params.size(); i++) {
            const Node& a = *call.kids[i];
            if (a.k != "var" || a.field >= 0 || a.s != f->params[i]->s ||
                !f->params[i]->kids.empty() || !it->second.params[i]->kids.empty()) { same = false; break; }
        }
        if (!same) break;
        f = &it->second;
    }
    return *f;
}

// Collect the functions a piece of code can reach, so unused ones are left out of the app.
void reach(std::map<std::string, Func>& funcs, const Node& n, std::set<std::string>& live) {
    if (n.k == "call") {
        auto it = funcs.find(n.s);
        if (it != funcs.end()) {
            for (auto& p : it->second.params) for (auto& d : p->kids) reach(funcs, *d, live);
            Func& target = resolveAlias(funcs, it->second);
            if (live.insert(target.name).second) reach(funcs, *target.body, live);
        }
    }
    for (auto& k : n.kids) if (k) reach(funcs, *k, live);
}

// ---------- portable VM bytecode generator ----------
struct VMGen {
    std::string code;
    std::map<std::string, Func>& funcs;
    Checker& ck;
    std::vector<std::pair<size_t, Func*>> calls;
    std::map<Func*, size_t> functionOffsets;
    struct Loop { std::vector<size_t> breaks, continues; };
    std::vector<Loop> loops;

    VMGen(std::map<std::string, Func>& f, Checker& c) : funcs(f), ck(c) {}
    void op(uint8_t v) { code.push_back((char)v); }
    void u32(uint32_t v) { code.append((const char*)&v, sizeof v); }
    void u64(uint64_t v) { code.append((const char*)&v, sizeof v); }
    void immediate(double v) { uint64_t bits; memcpy(&bits, &v, sizeof bits); op(LVM_PUSH_IMM); u64(bits); }
    void raw(uint64_t v) { op(LVM_PUSH_IMM); u64(v); }
    size_t jump(uint8_t instruction) { op(instruction); size_t at = code.size(); u32(0); return at; }
    void patch(size_t at, size_t target) {
        if (target > UINT32_MAX) throw std::runtime_error("interpreter bytecode is too large");
        uint32_t value = (uint32_t)target;
        memcpy(&code[at], &value, sizeof value);
    }
    void load(int slot, bool local) { op(LVM_LOAD); op(local ? 1 : 0); u32((uint32_t)slot); }
    void store(int slot, bool local) { op(LVM_STORE); op(local ? 1 : 0); u32((uint32_t)slot); }
    void builtin(int index, int argc) { op(LVM_CALL_BUILTIN); u32((uint32_t)index); u32((uint32_t)argc); }
    void line(const Node& n) {
        uint32_t packed = ((uint32_t)n.file << 24) | (uint32_t)std::min(n.line, 0xffffff);
        op(LVM_LINE); u32(packed);
    }
    void toText(char t) {
        const char* sym = t == 'n' ? "rt_num_text" : t == 'b' ? "rt_bool_text" :
                          t == 'p' ? "rt_pixel_text" : t == 'i' ? "rt_image_text" :
                          t == 'l' ? "rt_list_text" : t == 'm' ? "rt_map_text" : nullptr;
        if (sym) builtin(rtIndex(sym), 1);
    }
    void numeric(const std::string& operation) {
        if (operation == "+") op(LVM_ADD);
        else if (operation == "-") op(LVM_SUB);
        else if (operation == "*") op(LVM_MUL);
        else if (operation == "/") op(LVM_DIV);
        else if (operation == "%") builtin(rtIndex("rt_mod"), 2);
    }
    void compare(const std::string& operation, char type = 'n') {
        op(LVM_COMPARE);
        op(type);
        op(operation == "==" ? LVM_CMP_EQ : operation == "!=" ? LVM_CMP_NE :
           operation == ">" ? LVM_CMP_GT : operation == "<" ? LVM_CMP_LT :
           operation == ">=" ? LVM_CMP_GE : LVM_CMP_LE);
    }
    void expression(const Node& e) {
        if (e.k == "num" || e.k == "bool") { immediate(e.num); return; }
        if (e.k == "color") { raw((uint64_t)(uint32_t)e.num); return; }
        if (e.k == "str") { op(LVM_PUSH_STRING); u32((uint32_t)e.slot); return; }
        if (e.k == "var") {
            load(e.slot, e.local);
            if (e.field >= 0) { immediate((double)e.field); builtin(rtIndex("rt_field"), 2); }
            return;
        }
        if (e.k == "neg") { expression(*e.kids[0]); op(LVM_NEG); return; }
        if (e.k == "not") { expression(*e.kids[0]); op(LVM_NOT); return; }
        if (e.k == "bin") {
            const std::string& o = e.s;
            const Node& left = *e.kids[0];
            const Node& right = *e.kids[1];
            if (o == "and") {
                expression(left);
                size_t falseJump = jump(LVM_JUMP_IF_FALSE);
                expression(right);
                size_t endJump = jump(LVM_JUMP);
                patch(falseJump, code.size());
                immediate(0);
                patch(endJump, code.size());
                return;
            }
            if (o == "or") {
                expression(left);
                size_t rightJump = jump(LVM_JUMP_IF_FALSE);
                immediate(1);
                size_t endJump = jump(LVM_JUMP);
                patch(rightJump, code.size());
                expression(right);
                patch(endJump, code.size());
                return;
            }
            if (e.type == 's' && o == "+") {
                expression(left); toText(left.type);
                expression(right); toText(right.type);
                builtin(rtIndex("rt_concat"), 2);
                return;
            }
            expression(left);
            expression(right);
            if (o == "==" || o == "!=") {
                if (left.type == 's') {
                    builtin(rtIndex("rt_text_eq"), 2);
                    if (o == "!=") op(LVM_NOT);
                } else compare(o, left.type);
                return;
            }
            if (e.type == 'b') { compare(o, left.type); return; }
            numeric(o);
            return;
        }
        if (e.k == "call") {
            Func& f = resolveAlias(funcs, funcs.at(e.s));
            for (size_t i = 0; i < f.params.size(); ++i) {
                if (i < e.kids.size()) expression(*e.kids[i]);
                else expression(*f.params[i]->kids[0]);
            }
            op(LVM_CALL_USER);
            size_t at = code.size(); u32(0);
            u32((uint32_t)f.params.size());
            u32((uint32_t)f.nlocals);
            calls.push_back({at, &f});
            return;
        }
        if (e.bi == -2) {
            expression(*e.kids[0]); toText(e.kids[0]->type);
            builtin(rtIndex("rt_print"), 1);
            return;
        }
        if (e.bi <= -100) {
            int pidx = -100 - e.bi, flat = 0;
            for (int p = 0; p < pidx; ++p) flat += (int)ck.plugins[p].funcs.size();
            flat += e.slot;
            for (const auto& a : e.kids) expression(*a);
            builtin((int)(sizeof BI / sizeof *BI) + flat, (int)e.kids.size());
            return;
        }
        if (e.k != "lib") throw std::runtime_error("interpreter does not support expression node: " + e.k);
        for (const auto& a : e.kids) expression(*a);
        builtin(e.bi, (int)e.kids.size());
    }
    void statement(const Node& s) {
        if (s.k == "block") { for (const auto& child : s.kids) statement(*child); return; }
        line(s);
        if (s.k == "expr") { expression(*s.kids[0]); op(LVM_POP); return; }
        if (s.k == "assign") {
            const Node& v = *s.kids[0];
            const Node& rhs = *s.kids[1];
            if (v.field >= 0) {
                if (s.s == "=") {
                    load(v.slot, v.local); immediate((double)v.field); expression(rhs);
                    builtin(rtIndex("rt_set_field"), 3);
                } else {
                    // Match the native backend exactly: preserve the original color for the
                    // write, evaluate RHS, then read the (possibly side-effect-updated) channel.
                    load(v.slot, v.local); immediate((double)v.field);
                    expression(rhs);
                    load(v.slot, v.local); immediate((double)v.field);
                    builtin(rtIndex("rt_field"), 2);
                    op(LVM_SWAP);
                    numeric(s.s.substr(0, 1));
                    builtin(rtIndex("rt_set_field"), 3);
                }
                store(v.slot, v.local);
                return;
            }
            if (s.s == "=") { expression(rhs); store(v.slot, v.local); return; }
            expression(rhs);
            if (v.type == 's') toText(rhs.type);
            load(v.slot, v.local);
            op(LVM_SWAP);
            if (v.type == 's') builtin(rtIndex("rt_concat"), 2);
            else numeric(s.s.substr(0, 1));
            store(v.slot, v.local);
            return;
        }
        if (s.k == "if") {
            expression(*s.kids[0]);
            size_t no = jump(LVM_JUMP_IF_FALSE);
            statement(*s.kids[1]);
            if (s.kids.size() > 2) {
                size_t end = jump(LVM_JUMP);
                patch(no, code.size());
                statement(*s.kids[2]);
                patch(end, code.size());
            } else patch(no, code.size());
            return;
        }
        if (s.k == "while" || s.k == "game") {
            size_t top = code.size();
            line(s);
            if (s.k == "while") expression(*s.kids[0]);
            else builtin(rtIndex("rt_game_running"), 0);
            size_t out = jump(LVM_JUMP_IF_FALSE);
            loops.push_back({});
            statement(*s.kids[s.k == "while" ? 1 : 0]);
            for (size_t at : loops.back().continues) patch(at, top);
            size_t back = jump(LVM_JUMP); patch(back, top);
            size_t end = code.size();
            patch(out, end);
            for (size_t at : loops.back().breaks) patch(at, end);
            loops.pop_back();
            return;
        }
        if (s.k == "times" || s.k == "each") {
            const bool each = s.k == "each";
            const int counter = s.slot, endSlot = s.slot + 1;
            if (each) {
                expression(*s.kids[1]); store(counter, s.local);
                expression(*s.kids[2]); store(endSlot, s.local);
            } else {
                immediate(0); store(counter, s.local);
                expression(*s.kids[0]); store(endSlot, s.local);
            }
            size_t top = code.size();
            load(counter, s.local); load(endSlot, s.local); compare("<", 'n');
            size_t out = jump(LVM_JUMP_IF_FALSE);
            if (each) { load(counter, s.local); store(s.kids[0]->slot, s.kids[0]->local); }
            loops.push_back({});
            statement(*s.kids[each ? 3 : 1]);
            size_t increment = code.size();
            for (size_t at : loops.back().continues) patch(at, increment);
            load(counter, s.local); immediate(1); op(LVM_ADD); store(counter, s.local);
            size_t back = jump(LVM_JUMP); patch(back, top);
            size_t end = code.size();
            patch(out, end);
            for (size_t at : loops.back().breaks) patch(at, end);
            loops.pop_back();
            return;
        }
        if (s.k == "break") { loops.back().breaks.push_back(jump(LVM_JUMP)); return; }
        if (s.k == "continue") { loops.back().continues.push_back(jump(LVM_JUMP)); return; }
        if (s.k == "return") {
            if (s.kids.empty()) immediate(0);
            else expression(*s.kids[0]);
            op(LVM_RETURN);
            return;
        }
        throw std::runtime_error("interpreter does not support statement node: " + s.k);
    }
    void generate(const Node& main, const std::set<std::string>& live) {
        statement(main);
        op(LVM_HALT);
        for (auto& [name, f] : funcs) {
            if (!live.count(name)) continue;
            const size_t start = code.size();
            if (start > UINT32_MAX) throw std::runtime_error("interpreter bytecode is too large");
            functionOffsets[&f] = start;
            statement(*f.body);
            immediate(0);
            op(LVM_RETURN);
        }
        for (const auto& call : calls) {
            auto it = functionOffsets.find(call.second);
            if (it == functionOffsets.end()) throw std::runtime_error("internal interpreter error: missing function body for fn." + call.second->name);
            patch(call.first, it->second);
        }
    }
};

// ---------- x86-64 code generator ----------
// Every value is 8 bytes and is produced in rax. r15 = library table, r14 = globals.
struct Gen {
    std::string c;
    bool win;
    int depth = 0;                       // 8-byte pushes beyond the aligned frame
    std::map<std::string, Func>& funcs;
    Checker& ck;
    std::vector<std::pair<size_t, Func*>> fixups;
    struct Loop { std::vector<size_t> brk, cont; };
    std::vector<Loop> loops;
    std::vector<size_t> rets;
    Gen(bool w, std::map<std::string, Func>& f, Checker& k) : win(w), funcs(f), ck(k) {}

    void b(std::initializer_list<int> l) { for (int x : l) c += (char)x; }
    void d32(int32_t v) { c.append((const char*)&v, 4); }
    void imm(uint64_t v) { b({0x48, 0xB8}); c.append((const char*)&v, 8); }
    void num(double d) { uint64_t v; memcpy(&v, &d, 8); imm(v); }
    size_t jump(std::initializer_list<int> op) { b(op); d32(0); return c.size() - 4; }
    size_t jmp() { return jump({0xE9}); }
    size_t jz() { return jump({0x0F, 0x84}); }
    size_t jnz() { return jump({0x0F, 0x85}); }
    void patch(size_t at, size_t to) { int32_t r = (int32_t)(to - at - 4); memcpy(&c[at], &r, 4); }
    void here(size_t at) { patch(at, c.size()); }
    void back(size_t to) { size_t a = jmp(); patch(a, to); }
    void push() { b({0x50}); depth++; }
    void popRcx() { b({0x59}); depth--; }
    void truth() { b({0x48, 0xD1, 0xE0}); }                 // ZF set when the number is 0 or -0
    void load(int slot, bool local) { if (local) { b({0x48, 0x8B, 0x85}); d32(-8 * (slot + 1)); } else { b({0x49, 0x8B, 0x86}); d32(8 * slot); } }
    void loadRcx(int slot, bool local) { if (local) { b({0x48, 0x8B, 0x8D}); d32(-8 * (slot + 1)); } else { b({0x49, 0x8B, 0x8E}); d32(8 * slot); } }
    void store(int slot, bool local) { if (local) { b({0x48, 0x89, 0x85}); d32(-8 * (slot + 1)); } else { b({0x49, 0x89, 0x86}); d32(8 * slot); } }
    void xmm() { b({0x66, 0x48, 0x0F, 0x6E, 0xC0, 0x66, 0x48, 0x0F, 0x6E, 0xC9}); }   // xmm0 = rax, xmm1 = rcx
    void fromXmm() { b({0x66, 0x48, 0x0F, 0x7E, 0xC0}); }

    // Reserve n argument slots, keeping rsp 16-byte aligned at the call.
    int reserve(int n) { int s = n + ((depth + n) & 1); if (s) { b({0x48, 0x81, 0xEC}); d32(8 * s); depth += s; } return s; }
    void arg(int i) { b({0x48, 0x89, 0x84, 0x24}); d32(8 * i); }
    void release(int s) { if (s) { b({0x48, 0x81, 0xC4}); d32(8 * s); depth -= s; } }
    void finishLib(int index, int slots) {
        if (win) b({0x48, 0x89, 0xE1, 0x48, 0x83, 0xEC, 0x20});   // rcx = args, shadow space
        else b({0x48, 0x89, 0xE7});                               // rdi = args
        b({0x41, 0xFF, 0x97}); d32(8 * index);
        if (win) b({0x48, 0x83, 0xC4, 0x20});
        release(slots);
    }
    void lib(const char* sym, std::initializer_list<const Node*> nodes) {
        int s = reserve((int)nodes.size()), i = 0;
        for (const Node* n : nodes) { expr(*n); arg(i++); }
        finishLib(rtIndex(sym), s);
    }
    void libRax(const char* sym) { push(); int s = reserve(1); b({0x48, 0x8B, 0x84, 0x24}); d32(8 * s); arg(0); finishLib(rtIndex(sym), s); popRcx(); }
    void toText(char t) {
        if (t == 'n') libRax("rt_num_text"); else if (t == 'b') libRax("rt_bool_text");
        else if (t == 'p') libRax("rt_pixel_text"); else if (t == 'i') libRax("rt_image_text"); else if (t == 'l') libRax("rt_list_text"); else if (t == 'm') libRax("rt_map_text");
    }
    // rax = left, rcx = right -> call a two-value library function
    void pair(const char* sym) {
        b({0x51}); depth++; push();                                   // push right, then left
        int s = reserve(2);
        b({0x48, 0x8B, 0x84, 0x24}); d32(8 * s); arg(0);
        b({0x48, 0x8B, 0x84, 0x24}); d32(8 * s + 8); arg(1);
        finishLib(rtIndex(sym), s);
        b({0x48, 0x83, 0xC4, 0x10}); depth -= 2;
    }
    void arith(const std::string& o) {          // rax op rcx
        if (o == "%") { pair("rt_mod"); return; }
        if (o == "/") {
            b({0x48, 0x89, 0xCA, 0x48, 0xD1, 0xE2});      // rdx = rcx << 1
            size_t ok = jnz();
            int s = reserve(0); finishLib(rtIndex("rt_error_div"), s);
            here(ok);
        }
        xmm();
        b({0xF2, 0x0F, o == "+" ? 0x58 : o == "-" ? 0x5C : o == "*" ? 0x59 : 0x5E, 0xC1});
        fromXmm();
    }
    void boolFromFlag(int setcc) { b({0x0F, setcc, 0xC0, 0x0F, 0xB6, 0xC0, 0xF2, 0x0F, 0x2A, 0xC0}); fromXmm(); }

    void expr(const Node& e) {
        if (e.k == "num" || e.k == "bool") { num(e.num); return; }
        if (e.k == "color") { imm((uint64_t)(uint32_t)e.num); return; }
        if (e.k == "str") { b({0x49, 0x8B, 0x86}); strRefs.push_back({c.size(), e.slot}); d32(0); return; }
        if (e.k == "var") {
            load(e.slot, e.local);
            if (e.field >= 0) { b({0xB9}); d32(e.field * 8); b({0x48, 0xD3, 0xE8, 0x25}); d32(255); b({0xF2, 0x0F, 0x2A, 0xC0}); fromXmm(); }
            return;
        }
        if (e.k == "neg") { expr(*e.kids[0]); b({0x48, 0x0F, 0xBA, 0xF8, 0x3F}); return; }
        if (e.k == "not") { expr(*e.kids[0]); truth(); boolFromFlag(0x94); return; }
        if (e.k == "bin") {
            const std::string& o = e.s; const Node& l = *e.kids[0]; const Node& r = *e.kids[1];
            if (o == "and" || o == "or") {
                expr(l); truth(); size_t skip = o == "and" ? jz() : jnz();
                expr(r); size_t end = jmp();
                here(skip); num(o == "or"); here(end); return;
            }
            // A constant or plain variable on the right can go straight into rcx (no push/pop).
            bool direct = e.type != 's' && (l.type == 'n' || l.type == 'b') &&
                          (r.k == "num" || r.k == "bool" || (r.k == "var" && r.field < 0));
            if (direct) {
                expr(l);
                if (r.k == "var") loadRcx(r.slot, r.local);
                else { uint64_t v; memcpy(&v, &r.num, 8); b({0x48, 0xB9}); c.append((const char*)&v, 8); }
            } else {
            expr(l); if (e.type == 's') toText(l.type); push();
            expr(r); if (e.type == 's') toText(r.type);
            b({0x48, 0x89, 0xC1}); b({0x58}); depth--;              // rcx = right, rax = left
            }
            if (e.type == 's') { pair("rt_concat"); return; }
            if (o == "==" || o == "!=") {
                if (l.type == 's') { pair("rt_text_eq"); if (o == "!=") { truth(); boolFromFlag(0x94); } return; }
                if (l.type == 'n' || l.type == 'b') { xmm(); b({0x66, 0x0F, 0x2E, 0xC1}); }
                else b({0x48, 0x39, 0xC8});
                boolFromFlag(o == "==" ? 0x94 : 0x95); return;
            }
            if (e.type == 'b') {
                xmm();
                if (o == ">" || o == ">=") b({0x66, 0x0F, 0x2E, 0xC1}); else b({0x66, 0x0F, 0x2E, 0xC8});
                boolFromFlag(o == ">" || o == "<" ? 0x97 : 0x93); return;
            }
            arith(o); return;
        }
        if (e.k == "call") {
            Func& f = resolveAlias(funcs, funcs.at(e.s));
            int s = reserve((int)f.params.size());
            for (size_t i = 0; i < f.params.size(); i++) {
                if (i < e.kids.size()) expr(*e.kids[i]);
                else expr(*f.params[i]->kids[0]);
                arg((int)i);
            }
            fixups.push_back({jump({0xE8}), &f});
            release(s); return;
        }
        if (e.bi == -2) {                                   // show.txt
            expr(*e.kids[0]); toText(e.kids[0]->type); libRax("rt_print"); return;
        }
        if (e.bi <= -100) {                                 // plugin call: bi = -100 - pluginIndex, slot = funcIndex
            int pidx = -100 - e.bi;
            int fidx = e.slot;
            // compute flat index into plugin function table
            int flat = 0;
            for (int p = 0; p < pidx; p++) flat += (int)ck.plugins[p].funcs.size();
            flat += fidx;
            int base = (int)(sizeof BI / sizeof *BI) + flat;
            int s = reserve((int)e.kids.size());
            for (size_t i = 0; i < e.kids.size(); i++) { expr(*e.kids[i]); arg((int)i); }
            finishLib(base, s);
            return;
        }
        if (e.s == "math.sqrt") {                          // one CPU instruction instead of a library call
            expr(*e.kids[0]); b({0x66, 0x48, 0x0F, 0x6E, 0xC0, 0xF2, 0x0F, 0x51, 0xC0}); fromXmm(); return;
        }
        if (e.s == "math.abs") { expr(*e.kids[0]); b({0x48, 0x0F, 0xBA, 0xF0, 0x3F}); return; }   // clear sign bit
        int s = reserve((int)e.kids.size());
        for (size_t i = 0; i < e.kids.size(); i++) { expr(*e.kids[i]); arg((int)i); }
        finishLib(e.bi, s);
    }
    std::vector<std::pair<size_t, int>> strRefs;
    bool debug = false;
    int funcId = 0;                      // 0 = top level, used by the debugger

    void markLine(const Node& s) {
        b({0x49, 0xC7, 0x86}); d32(0); d32((s.file << 24) | std::min(s.line, 0xffffff));
        if (!debug) return;
        int slots = reserve(2);
        b({0x48, 0x89, 0xE8}); arg(0);                                 // the frame, to read locals
        num(funcId); arg(1);
        finishLib(rtIndex("rt_dbg_line"), slots);
    }
    void loopEnd(size_t contTarget, size_t top) {
        for (size_t a : loops.back().cont) patch(a, contTarget);
        back(top);
        for (size_t a : loops.back().brk) here(a);
        loops.pop_back();
    }
    void stmt(const Node& s) {
        if (s.k == "block") { for (auto& x : s.kids) stmt(*x); return; }
        if (!debug || (s.k != "while" && s.k != "game")) markLine(s);   // loops mark themselves
        if (s.k == "expr") { expr(*s.kids[0]); return; }
        if (s.k == "assign") {
            const Node& v = *s.kids[0];
            if (v.field >= 0) {
                int slots = reserve(3);
                load(v.slot, v.local); arg(0);
                num(v.field); arg(1);
                if (s.s == "=") expr(*s.kids[1]);
                else {
                    expr(*s.kids[1]); push(); load(v.slot, v.local);
                    b({0xB9}); d32(v.field * 8); b({0x48, 0xD3, 0xE8, 0x25}); d32(255); b({0xF2, 0x0F, 0x2A, 0xC0}); fromXmm();
                    popRcx(); arith(s.s.substr(0, 1));
                }
                arg(2); finishLib(rtIndex("rt_set_field"), slots); store(v.slot, v.local); return;
            }
            expr(*s.kids[1]);
            if (s.s != "=") {
                if (v.type == 's') toText(s.kids[1]->type);
                b({0x48, 0x89, 0xC1}); load(v.slot, v.local);        // rcx = rhs, rax = current (no push/pop!)
                if (v.type == 's') pair("rt_concat"); else arith(s.s.substr(0, 1));
            }
            store(v.slot, v.local); return;
        }
        if (s.k == "if") {
            expr(*s.kids[0]); truth(); size_t no = jz();
            stmt(*s.kids[1]);
            if (s.kids.size() > 2) { size_t end = jmp(); here(no); stmt(*s.kids[2]); here(end); } else here(no);
            return;
        }
        if (s.k == "while") {
            size_t top = c.size(); markLine(s); expr(*s.kids[0]); truth(); size_t out = jz();
            loops.push_back({}); stmt(*s.kids[1]); loopEnd(top, top); here(out); return;
        }
        if (s.k == "game") {
            size_t top = c.size(); markLine(s); int sl = reserve(0); finishLib(rtIndex("rt_game_running"), sl); truth(); size_t out = jz();
            loops.push_back({}); stmt(*s.kids[0]); loopEnd(top, top); here(out); return;
        }
        if (s.k == "times" || s.k == "each") {
            bool each = s.k == "each"; int i = s.slot, end = s.slot + 1;
            if (each) { expr(*s.kids[1]); store(i, s.local); expr(*s.kids[2]); store(end, s.local); }
            else { num(0); store(i, s.local); expr(*s.kids[0]); store(end, s.local); }
            size_t top = c.size();
            loadRcx(end, s.local); load(i, s.local); xmm();           // rcx = end, rax = i (no push/pop!)
            b({0x66, 0x0F, 0x2E, 0xC8});                              // end vs i
            size_t out = jump({0x0F, 0x86});                  // jbe: stop when i >= end
            if (each) { load(i, s.local); store(s.kids[0]->slot, s.kids[0]->local); }
            loops.push_back({}); stmt(*s.kids[each ? 3 : 1]);
            size_t cont = c.size();
            num(1); b({0x48, 0x89, 0xC1}); load(i, s.local); arith("+"); store(i, s.local);
            loopEnd(cont, top); here(out); return;
        }
        if (s.k == "break") { loops.back().brk.push_back(jmp()); return; }
        if (s.k == "continue") { loops.back().cont.push_back(jmp()); return; }
        if (s.k == "return") { if (!s.kids.empty()) expr(*s.kids[0]); rets.push_back(jmp()); return; }
    }
    void prologue(int nlocals) {
        b({0x55, 0x48, 0x89, 0xE5});                                   // push rbp; mov rbp, rsp
        int bytes = ((nlocals * 8 + 15) / 16) * 16;
        for (int left = bytes; left > 0; left -= 4096) {               // touch each page (needed on Windows)
            b({0x48, 0x81, 0xEC}); d32(std::min(left, 4096)); b({0x48, 0x85, 0x24, 0x24});
        }
        if (bytes) {                                     // zero the locals with rep stosq
            b({0x31, 0xC0, 0x48, 0x89, 0xE7, 0xB9}); d32(bytes / 8); b({0xFC, 0xF3, 0x48, 0xAB});
        }
    }
    void function(Func& f) {
        f.offset = c.size(); rets.clear(); depth = 0;
        if (win) b({0x57, 0x57});                                     // rdi is callee-saved on Windows
        int shift = win ? 16 : 0;
        prologue(f.nlocals);
        b({0x49, 0xFF, 0x86}); d32(8);                                 // ++call depth
        b({0x49, 0x81, 0xBE}); d32(8); d32(5000);
        size_t ok = jump({0x0F, 0x8E});
        int s = reserve(0); finishLib(rtIndex("rt_error_depth"), s);
        here(ok);
        for (size_t i = 0; i < f.params.size(); i++) { b({0x48, 0x8B, 0x85}); d32(16 + shift + 8 * (int)i); store((int)i, true); }
        stmt(*f.body);
        b({0x31, 0xC0});                                               // fell off the end: zero
        for (size_t a : rets) here(a);
        b({0x49, 0xFF, 0x8E}); d32(8);
        b({0x48, 0x89, 0xEC, 0x5D});
        if (win) b({0x5F, 0x5F});
        b({0xC3});
    }
};
}  // namespace

Program compileFile(const std::string& path, bool windows, bool debug, const std::map<std::string, std::string>* overlay,
                    bool generateNative, bool generateBytecode) {
    FILES.clear();
    OVERLAY = overlay;
    std::map<std::string, Func> funcs; std::set<std::string> used; std::vector<Plugin> pendingPlugins;
    Node main; main.k = "block";
    Parser p(funcs, used, pendingPlugins); p.parseFile(path, main);
    // merge plugin declarations by library path
    std::vector<Plugin> plugins;
    for (auto& pl : pendingPlugins) {
        Plugin* dst = nullptr;
        for (auto& e : plugins) if (e.lib == pl.lib) { dst = &e; break; }
        if (!dst) { plugins.push_back(Plugin{pl.lib,{}}); dst = &plugins.back(); }
        for (auto& fn : pl.funcs) {
            for (auto& ex : dst->funcs) if (ex.name == fn.name) err(0, 1, "plugin function " + fn.name + " is declared twice");
            dst->funcs.push_back(fn);
        }
    }
    Checker ck{funcs, {}, nullptr, nullptr, 2, 0, false, {}, plugins};
    ck.stmt(main);
    for (auto& [n, f] : funcs) ck.function(f);
    for (auto& [n, f] : funcs) if (f.ret != 'v' && !returns(*f.body)) err(f.file, f.line, "fn." + n + " does not return a value on every path");

    std::set<std::string> live;
    if (generateNative || generateBytecode) reach(funcs, main, live);

    std::string nativeCode;
    std::string bytecode;

    if (generateNative) {
        // Names and types of every variable, so the debugger can show them.
        std::string info;
        int infoSlot = -1;
        if (debug) {
            auto describe = [&](const std::string& name, const std::map<std::string, Var>& vars) {
                info += name;
                for (auto& [n, v] : vars) info += "\t" + n + ":" + std::string(1, v.type) + ":" + std::to_string(v.slot);
                info += "\n";
            };
            describe("main", ck.globals);
            for (auto& [n, f] : funcs) if (live.count(n)) describe("fn." + n, ck.localsOf[n]);
            infoSlot = (int)ck.strings.size(); ck.strings.push_back(info);
        }

        Gen g(windows, funcs, ck);
        g.debug = debug;
        // entry(table, globals): save callee-saved registers, set up r15/r14, run top level
        g.b({0x41, 0x57, 0x41, 0x56, 0x57, 0x53});
        if (windows) g.b({0x49, 0x89, 0xCF, 0x49, 0x89, 0xD6}); else g.b({0x49, 0x89, 0xFF, 0x49, 0x89, 0xF6});
        g.b({0x55, 0x48, 0x89, 0xE5});
        if (debug) {
            int slots = g.reserve(1);
            g.b({0x49, 0x8B, 0x86}); g.strRefs.push_back({g.c.size(), infoSlot}); g.d32(0);
            g.arg(0); g.finishLib(rtIndex("rt_dbg_start"), slots);
        }
        g.stmt(main);
        g.b({0x48, 0x89, 0xEC, 0x5D, 0x5B, 0x5F, 0x41, 0x5E, 0x41, 0x5F, 0xC3});
        for (auto& [n, f] : funcs) if (live.count(n)) { g.funcId++; g.function(f); }
        for (auto& [at, f] : g.fixups) g.patch(at, f->offset);
        for (auto& [at, idx] : g.strRefs) { int32_t off = 8 * (ck.nglobals + idx); memcpy(&g.c[at], &off, 4); }
        nativeCode = std::move(g.c);
    }

    if (generateBytecode) {
        VMGen vm(funcs, ck);
        vm.generate(main, live);
        bytecode = std::move(vm.code);
    }

    Program out;
    out.code = std::move(nativeCode);
    out.bytecode = std::move(bytecode);
    out.globals = ck.nglobals;
    out.strings = ck.strings;
    out.files = FILES;
    out.plugins = plugins;
    out.usesWindow = ck.usesWindow;
    return out;
}
