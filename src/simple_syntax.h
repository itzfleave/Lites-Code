#pragma once

#include <cctype>
#include <string>
#include <vector>

namespace lites {

inline std::string trimSimple(const std::string& value) {
    std::size_t first = 0;
    while (first < value.size() && std::isspace(static_cast<unsigned char>(value[first]))) ++first;
    std::size_t last = value.size();
    while (last > first && std::isspace(static_cast<unsigned char>(value[last - 1]))) --last;
    return value.substr(first, last - first);
}

inline bool startsWordSimple(const std::string& value, const std::string& word) {
    return value.size() >= word.size() && value.compare(0, word.size(), word) == 0 &&
           (value.size() == word.size() || std::isspace(static_cast<unsigned char>(value[word.size()])) || value[word.size()] == '(');
}

inline std::size_t findCommentSimple(const std::string& line) {
    bool quoted = false;
    bool escaped = false;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const char c = line[i];
        if (quoted && c == '\\' && !escaped) { escaped = true; continue; }
        if (c == '"' && !escaped) quoted = !quoted;
        if (!quoted && c == '/' && line[i + 1] == '/') return i;
        escaped = false;
    }
    return std::string::npos;
}

inline std::string equalitySimple(std::string value) {
    bool quoted = false;
    bool escaped = false;
    for (std::size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (quoted && c == '\\' && !escaped) { escaped = true; continue; }
        if (c == '"' && !escaped) quoted = !quoted;
        if (!quoted && c == '=' &&
            (i == 0 || (value[i - 1] != '=' && value[i - 1] != '!' && value[i - 1] != '<' && value[i - 1] != '>')) &&
            (i + 1 == value.size() || value[i + 1] != '=')) {
            value.insert(i, 1, '=');
            ++i;
        }
        escaped = false;
    }
    return value;
}

inline bool isBareNameSimple(const std::string& value) {
    if (value.empty() || !(std::isalpha(static_cast<unsigned char>(value[0])) || value[0] == '_')) return false;
    for (char c : value) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
    return true;
}

// Convert the friendly, line-based syntax into the core grammar.
// Existing brace/semicolon programs are left compatible.
inline std::string normalizeSimpleSyntax(const std::string& source) {
    std::string output;
    std::vector<std::string> blocks;
    std::vector<std::string> matchExpressions;
    std::vector<bool> matchFirst;
    std::size_t start = 0;
    if (source.compare(0, 3, "\xEF\xBB\xBF") == 0) {
        output.assign(source, 0, 3);
        start = 3;
    }

    while (start <= source.size()) {
        const std::size_t end = source.find('\n', start);
        std::string original = source.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!original.empty() && original.back() == '\r') original.pop_back();

        const std::size_t commentAt = findCommentSimple(original);
        const std::string code = commentAt == std::string::npos ? original : original.substr(0, commentAt);
        const std::string comment = commentAt == std::string::npos ? std::string() : original.substr(commentAt);
        const std::string clean = trimSimple(code);
        std::size_t indentCount = 0;
        while (indentCount < code.size() && (code[indentCount] == ' ' || code[indentCount] == '\t')) ++indentCount;
        const std::string indent = code.substr(0, indentCount);

        auto emit = [&](const std::string& value) {
            output += value;
            if (!comment.empty()) output += " " + comment;
            output += '\n';
        };
        auto addSemicolon = [&](const std::string& value) {
            std::string v = trimSimple(value);
            if (!v.empty() && v.back() != ';' && v.back() != '{' && v.back() != '}') v += ';';
            emit(indent + v);
        };

        if (clean.empty()) {
            output += original;
            output += '\n';
        } else if (clean == "end" && !blocks.empty()) {
            emit(indent + "}");
            if (blocks.back() == "match") {
                blocks.pop_back();
                matchExpressions.pop_back();
                matchFirst.pop_back();
            } else {
                blocks.pop_back();
            }
        } else if (startsWordSimple(clean, "else when")) {
            const std::string condition = trimSimple(clean.substr(9));
            emit(indent + "else when " + equalitySimple(condition) + " do");
        } else if (startsWordSimple(clean, "else if") && !blocks.empty() && blocks.back() == "if") {
            const std::string condition = trimSimple(clean.substr(7));
            emit(indent + "} else if (" + equalitySimple(condition) + ") {");
        } else if (clean == "else") {
            if (!blocks.empty() && blocks.back() == "when") emit(indent + "else do");
            else if (!blocks.empty() && blocks.back() == "if") emit(indent + "} else {");
            else emit(original);
        } else if (startsWordSimple(clean, "when")) {
            const std::string condition = trimSimple(clean.substr(4));
            emit(indent + "{when " + equalitySimple(condition) + " do");
            blocks.push_back("when");
        } else if (startsWordSimple(clean, "enum")) {
            const std::string enumName = trimSimple(clean.substr(4));
            if (isBareNameSimple(enumName)) {
                emit(indent + "enum " + enumName + " {");
                blocks.push_back("enum");
            } else emit(original);
        } else if (!blocks.empty() && blocks.back() == "enum") {
            addSemicolon(clean);
        } else if (startsWordSimple(clean, "match")) {
            const std::string expression = trimSimple(clean.substr(5));
            if (!expression.empty()) {
                // A false first branch lets case clauses become one native if/else chain.
                emit(indent + "if (false) {");
                blocks.push_back("match");
                matchExpressions.push_back(expression);
                matchFirst.push_back(true);
            } else {
                emit(original);
            }
        } else if (startsWordSimple(clean, "case") && !blocks.empty() && blocks.back() == "match") {
            const std::string value = trimSimple(clean.substr(4));
            if (!value.empty()) {
                emit(indent + "} else if (" + matchExpressions.back() + " == " + value + ") {");
                matchFirst.back() = false;
            } else {
                emit(original);
            }
        } else if (clean == "default" && !blocks.empty() && blocks.back() == "match") {
            emit(indent + "} else {");
            matchFirst.back() = false;
        } else if (startsWordSimple(clean, "for")) {
            // Readable range loop: for var.i in range (start, end)
            const std::string specification = trimSimple(clean.substr(3));
            if (specification.rfind("var.", 0) == 0 && specification.find(" in range") != std::string::npos) {
                emit(indent + "loop.each (" + specification + ") {");
                blocks.push_back("for");
            } else {
                emit(original);
            }
        } else if (startsWordSimple(clean, "repeat")) {
            const std::string count = trimSimple(clean.substr(6));
            emit(indent + "loop.times = " + count + " {");
            blocks.push_back("repeat");
        } else if (startsWordSimple(clean, "while") && clean.find('{') == std::string::npos) {
            const std::string condition = trimSimple(clean.substr(5));
            emit(indent + "loop.while (" + equalitySimple(condition) + ") {");
            blocks.push_back("while");
        } else if (startsWordSimple(clean, "if") && clean.find('{') == std::string::npos) {
            const std::string condition = trimSimple(clean.substr(2));
            emit(indent + "if (" + equalitySimple(condition) + ") {");
            blocks.push_back("if");
        } else if (clean == "game") {
            emit(indent + "loop.game {");
            blocks.push_back("game");
        } else if (clean.rfind("fn.", 0) == 0 && clean.find('{') == std::string::npos && clean.back() != ';') {
            std::string header = trimSimple(clean.substr(3));
            if (header.find('(') == std::string::npos) header += " ()";
            emit(indent + "fn." + header + " {");
            blocks.push_back("function");
        } else if (startsWordSimple(clean, "show")) {
            std::string value = trimSimple(clean.substr(4));
            if (value.empty()) value = "\"\"";
            addSemicolon("show.txt (" + value + ")");
        } else if (startsWordSimple(clean, "ask")) {
            const std::string marker = " save ";
            const std::size_t saveAt = clean.rfind(marker);
            if (saveAt != std::string::npos) {
                const std::string prompt = trimSimple(clean.substr(4, saveAt - 4));
                const std::string target = trimSimple(clean.substr(saveAt + marker.size()));
                if (target.rfind("var.", 0) == 0 && prompt.size() >= 2 && prompt.front() == '"' && prompt.back() == '"')
                    addSemicolon(target + " = input.read (" + prompt + ")");
                else addSemicolon(clean);
            } else addSemicolon(clean);
        } else if (startsWordSimple(clean, "return") || clean == "break" || clean == "continue" ||
                   clean.rfind("var.", 0) == 0 || startsWordSimple(clean, "use")) {
            addSemicolon(clean);
        } else if (clean.find('(') != std::string::npos && !clean.empty() && clean.back() == ')') {
            addSemicolon(clean);
        } else if (isBareNameSimple(clean)) {
            addSemicolon(clean + " ()");
        } else {
            emit(original);
        }

        if (end == std::string::npos) break;
        start = end + 1;
    }
    return output;
}

} // namespace lites
