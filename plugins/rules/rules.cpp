// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Centlake Software AB

// The rules plugin: the user's own rules for the model, in every project --
// "never use printf, use the Trace macro", "string helpers are in common/str.h"
// -- in the system prompt of every session.
//
// Loaded with /add-plugin rules, or `plugin.rules = ro`. The rules are lines
// in ~/.tapto/plugins/rules/rules.md, the plugin's place among the user's
// settings, and the user adds them with the plugin's command:
//
//   /rules                 the rules, numbered
//   /rules <rule>          a rule added
//   /rules remove <n>      rule n removed
//
// When the model gets something wrong, the user asks it to put the lesson in
// one sentence and adds that with /rules. The model never writes the file
// itself: it has no tool here, and ~/.tapto is out of its reach. That is the
// point -- a rule is an instruction in every later session, so it is text the
// user wrote, never text the model was talked into writing by a file or a
// command's output (the memory plugin's notes are the model's, and so are
// only notes). The file may be edited by hand as well; it is read anew at
// every prompt rebuild.

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

#include <nlohmann/json.hpp>

#include "rules_file.h"
#include "tapto/plugin.h"

using json = nlohmann::json;
using scom::SRESULT;
using tapto::TaptoString;
namespace fs = std::filesystem;

namespace {

constexpr const char* kRulesFile = "rules.md";

SRESULT hand_out(std::string_view s, char*& out) {
    TaptoString t = TaptoString::copy(s);
    if (!t) return scom::ERR_NO_MEMORY;
    out = t.detach();
    return scom::OK;
}

void release_host() {
    if (tapto::ITaptoHost*& h = tapto::plugin_host()) {
        h->Release();
        h = nullptr;
    }
}

void log(const std::string& line) {
    if (tapto::ITaptoHost* h = tapto::plugin_host()) h->Log(("[rules] " + line).c_str());
}

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

// The file's text; an absent or unreadable file is empty.
std::string read_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return "";
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Written beside and renamed over, so a crash midway leaves the old rules,
// not half of the new.
bool write_file(const fs::path& file, const std::string& text, std::string& error) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    const fs::path tmp = file.parent_path() / (file.filename().u8string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out || !(out << text) || !out.flush()) {
            error = "could not write " + tmp.u8string();
            return false;
        }
    }
    fs::rename(tmp, file, ec);
    if (ec) {
        error = "could not replace " + file.u8string() + ": " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

class RulesPlugin final : public scom::Base,
                          public tapto::ITaptoPlugin,
                          public tapto::ITaptoPluginUnload,
                          public tapto::ITaptoPluginPrompt,
                          public tapto::ITaptoPluginCommands {
public:
    SCOM_IMPLEMENT_BASE_EX(RulesPlugin, tapto::ITaptoPlugin)
    SCOM_BEGIN_INTERFACE_MAP(RulesPlugin)
        SCOM_INTERFACE(tapto::ITaptoPlugin)
        SCOM_INTERFACE(tapto::ITaptoPluginUnload)
        SCOM_INTERFACE(tapto::ITaptoPluginPrompt)
        SCOM_INTERFACE(tapto::ITaptoPluginCommands)
    SCOM_END_INTERFACE_MAP()

    SRESULT SCOM_CALL Describe(char*& json_out) override {
        const json d = {
            {"name", "rules"},
            {"version", "1.0.0"},
            {"command",
             {{"usage", "/rules [<rule> | remove <n>]"},
              {"description", "your rules for the model, in every project"}}},
            {"tools", json::array()},
        };
        return hand_out(d.dump(), json_out);
    }

    SRESULT SCOM_CALL Configure(const char* json_config) override {
        try {
            const json c = json::parse(json_config ? json_config : "{}", nullptr, false);
            const std::string dir = c.is_object() && c.contains("user_folder") &&
                                            c["user_folder"].is_string()
                                        ? c["user_folder"].get<std::string>()
                                        : std::string();
            m_file = dir.empty() ? fs::path() : fs::u8path(dir) / kRulesFile;
        } catch (const std::exception& e) {
            // Nothing may leave a call as an exception.
            log(std::string("Configure failed: ") + e.what());
            return scom::ERR_BAD_ARGUMENT;
        }
        return scom::OK;
    }

    SRESULT SCOM_CALL CallTool(const char* name, const char*, char*& result_out) override {
        return hand_out(std::string("ERROR: the rules plugin has no tool ") + (name ? name : ""),
                        result_out);
    }

    SRESULT SCOM_CALL Prompt(char*& text_out) override {
        std::string text;
        try {
            if (!m_file.empty()) text = rules::rules_prompt(read_file(m_file));
        } catch (const std::exception& e) {
            log(std::string("Prompt failed: ") + e.what());
            text.clear();
        }
        return hand_out(text, text_out);
    }

    SRESULT SCOM_CALL RunCommand(const char* args, char*& text_out) override {
        std::string text;
        try {
            text = run(trim(args ? args : ""));
        } catch (const std::exception& e) {
            log(std::string("RunCommand failed: ") + e.what());
            text = std::string("The rules could not be changed: ") + e.what();
        }
        return hand_out(text, text_out);
    }

    SRESULT SCOM_CALL Shutdown() override {
        release_host();
        return scom::OK;
    }

private:
    ~RulesPlugin() { release_host(); }

    std::string run(const std::string& args) {
        if (m_file.empty())
            return "The program gave the rules plugin no folder, so there are no rules.";
        const std::string where = m_file.u8string();
        std::string text = read_file(m_file);

        if (args.empty()) {
            const auto list = rules::list_rules(text);
            if (list.empty())
                return "No rules yet. /rules <rule> adds one, to " + where + ".";
            std::string out = "Your rules (" + where + "):";
            for (std::size_t i = 0; i < list.size(); ++i)
                out += "\n  " + std::to_string(i + 1) + ". " + list[i];
            return out + "\n/rules remove <n> removes one.";
        }

        std::string error;
        if (args == "remove" || args.rfind("remove ", 0) == 0) {
            const std::string number = trim(args.substr(6));
            if (number.empty() ||
                number.find_first_not_of("0123456789") != std::string::npos ||
                number.size() > 6)
                return "usage: /rules remove <n>, the number /rules shows";
            const std::size_t n = static_cast<std::size_t>(std::stoul(number));
            const auto list = rules::list_rules(text);
            if (!rules::remove_rule(text, n))
                return "There is no rule " + number + "; /rules lists them.";
            if (!write_file(m_file, text, error)) return "The rule was not removed: " + error;
            return "Removed rule " + number + ": " + list[n - 1];
        }

        const std::string rule = rules::one_line(args);
        if (!write_file(m_file, rules::add_rule(text, rule), error))
            return "The rule was not added: " + error;
        return "Added rule " + std::to_string(rules::list_rules(text).size() + 1) + ": " + rule +
               "\nThe model follows it from the next prompt, in every project.";
    }

    fs::path m_file; // rules.md in the user folder; empty when none was given
    tapto::PluginObjectCount m_count;
};

} // namespace

TAPTO_PLUGIN_EXPORT SRESULT SCOM_CALL TaptoGetPlugin(tapto::ITaptoHost* host,
                                                     const scom::GUID& riid, void** ppv) {
    if (!host || !ppv) return scom::ERR_BAD_ARGUMENT;
    *ppv = nullptr;
    if (!tapto::plugin_host()) {
        host->AddRef();
        tapto::plugin_host() = host;
    }
    auto* p = new RulesPlugin;
    const SRESULT r = p->QueryInterface(riid, ppv);
    p->Release();
    return r;
}

TAPTO_PLUGIN_EXPORT SRESULT SCOM_CALL TaptoCanUnloadNow() {
    return tapto::plugin_objects() == 0 ? scom::OK : scom::ST_FALSE;
}
