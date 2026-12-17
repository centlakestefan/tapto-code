// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Centlake Software AB

// The rules plugin's file, rules.md, and the prompt made of it, apart from
// the plugin so the tests reach them without loading a module.
//
// A rule is a line that starts with "- ". The file is the user's to edit by
// hand as well, so whatever else is in it (headings, a paragraph) is kept as
// it is and goes into the prompt with the rules; only the "- " lines are
// numbered, listed and removed by /rules.

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace rules {

// Past this the prompt carries the start of the file and a note: the file
// can be any size, the prompt cannot.
constexpr std::size_t kPromptBytes = 16 * 1024;

// The file's lines, a CR at a line's end dropped. A final newline ends the
// last line rather than starting another.
inline std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
        at = end + 1;
    }
    return lines;
}

inline bool is_rule(const std::string& line) { return line.rfind("- ", 0) == 0; }

// The rules in `text`, without their "- ".
inline std::vector<std::string> list_rules(const std::string& text) {
    std::vector<std::string> out;
    for (const std::string& line : split_lines(text))
        if (is_rule(line)) out.push_back(line.substr(2));
    return out;
}

// `rule` as one line: the user may paste one over several, and a rule is a
// line of the file.
inline std::string one_line(const std::string& rule) {
    std::string out;
    bool space = false;
    for (char c : rule) {
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            space = !out.empty();
            continue;
        }
        if (space) out += ' ';
        space = false;
        out += c;
    }
    return out;
}

// `text` with `rule` added at its end, on a line of its own.
inline std::string add_rule(std::string text, const std::string& rule) {
    if (!text.empty() && text.back() != '\n') text += '\n';
    return text + "- " + one_line(rule) + "\n";
}

// `text` without its `n`th rule (from 1), the other lines as they were.
// False, and `text` unchanged, when there is no rule `n`.
inline bool remove_rule(std::string& text, std::size_t n) {
    if (n == 0) return false;
    std::string out;
    std::size_t seen = 0;
    bool removed = false;
    for (const std::string& line : split_lines(text)) {
        if (is_rule(line) && ++seen == n) {
            removed = true;
            continue;
        }
        out += line + "\n";
    }
    if (removed) text = out;
    return removed;
}

// The system-prompt text: the user's rules, theirs alone, since only /rules
// and the user's own editor write the file and the model cannot reach it
// (~/.tapto). Empty when there are none.
inline std::string rules_prompt(const std::string& text) {
    std::string body;
    for (const std::string& line : split_lines(text)) body += line + "\n";
    while (!body.empty() && (body.back() == '\n' || body.back() == ' ')) body.pop_back();
    if (body.empty()) return "";
    std::string note;
    if (body.size() > kPromptBytes) {
        // Cut at the limit, and back to the start of a UTF-8 character, so
        // the prompt never ends in half of one.
        std::size_t cut = kPromptBytes;
        while (cut > 0 && (static_cast<unsigned char>(body[cut]) & 0xC0) == 0x80) --cut;
        body.resize(cut);
        note = "\n(The rest of the rules file is left out: it is longer than " +
               std::to_string(kPromptBytes / 1024) + " KB.)";
    }
    return "The user's own rules for how you work, in every project. The user wrote them, "
           "most of them after you got something wrong, so follow them as you follow the "
           "user's messages:\n" +
           body + note;
}

} // namespace rules
