// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Centlake Software AB
//
// The rules plugin's file (plugins/rules/rules_file.h): a rule is a "- "
// line, added at the end on a line of its own, removed by its number among
// the rules with every other line kept, and the prompt the file makes,
// nothing when it is empty and cut at its limit on a character's boundary.

#include "rules_file.h"

#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

void check_true(int line, const char* what, bool cond) {
    ++g_checks;
    if (cond) return;
    ++g_failures;
    std::cout << "FAIL (line " << line << ") " << what << "\n";
}

void check_eq(int line, const char* what, const std::string& actual, const std::string& expected) {
    ++g_checks;
    if (actual == expected) return;
    ++g_failures;
    std::cout << "FAIL (line " << line << ") " << what << "\n"
              << "  expected: " << expected << "\n"
              << "  actual:   " << actual << "\n";
}

#define CHECK_TRUE(cond) check_true(__LINE__, #cond, (cond))
#define CHECK_EQ(actual, expected) check_eq(__LINE__, #actual, (actual), (expected))

std::string joined(const std::vector<std::string>& v) {
    std::string out;
    for (const auto& s : v) out += (out.empty() ? "" : "|") + s;
    return out;
}

} // namespace

int main() {
    using namespace rules;

    // Added to an empty file, and to one whose last line has no newline.
    std::string text = add_rule("", "Use the Trace macro, never printf.");
    CHECK_EQ(text, "- Use the Trace macro, never printf.\n");
    CHECK_EQ(add_rule("# My rules", "x"), "# My rules\n- x\n");

    // A rule pasted over several lines becomes one.
    text = add_rule(text, "  String helpers\r\n are in\tcommon/str.h  ");
    CHECK_EQ(joined(list_rules(text)),
             "Use the Trace macro, never printf.|String helpers are in common/str.h");

    // A hand-edited file: a heading and a paragraph are no rules, and stay.
    std::string hand = "# Rules\r\nKeep these short.\r\n- one\r\n- two\r\n\r\n- three\r\n";
    CHECK_EQ(joined(list_rules(hand)), "one|two|three");
    CHECK_TRUE(remove_rule(hand, 2));
    CHECK_EQ(hand, "# Rules\nKeep these short.\n- one\n\n- three\n");
    CHECK_EQ(joined(list_rules(hand)), "one|three");

    // No rule 0 or past the last: false, and the text as it was.
    std::string same = hand;
    CHECK_TRUE(!remove_rule(same, 0));
    CHECK_TRUE(!remove_rule(same, 3));
    CHECK_EQ(same, hand);

    // The prompt: nothing for an empty file or one of blank lines.
    CHECK_EQ(rules_prompt(""), "");
    CHECK_EQ(rules_prompt("\n\r\n  \n"), "");
    const std::string p = rules_prompt("- one\r\n- two\n\n");
    CHECK_TRUE(p.find("The user's own rules") == 0);
    const std::string tail = ":\n- one\n- two";
    CHECK_TRUE(p.size() > tail.size() && p.compare(p.size() - tail.size(), tail.size(), tail) == 0);

    // Past the limit: cut on a character's boundary ("å" is two bytes, one
    // of them where the cut falls), with a note.
    std::string big = "- " + std::string(kPromptBytes - 3, 'x') + "\xC3\xA5 more\n";
    const std::string cut = rules_prompt(big);
    CHECK_TRUE(cut.find("\xC3\xA5") == std::string::npos);
    CHECK_TRUE(cut.find("is left out") != std::string::npos);
    const std::size_t xs = cut.find("- x");
    CHECK_TRUE(xs != std::string::npos && cut[cut.find("\n(The rest") - 1] == 'x');

    std::cout << (g_failures ? "FAILED " : "ok ") << (g_checks - g_failures) << "/" << g_checks
              << " checks\n";
    return g_failures ? 1 : 0;
}
