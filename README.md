# tapto-code

[![CI](https://github.com/centlakestefan/tapto-code/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/centlakestefan/tapto-code/actions/workflows/ci.yml)
[![License: Apache 2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](LICENSE)
![C++17](https://img.shields.io/badge/C%2B%2B-17-blue.svg)

A small, dependency-light command-line AI coding assistant for Windows and
Linux. Chat with an AI model in your terminal and let it work in the current
folder — read and edit files, search the tree, and run commands you've
approved — all from a single self-contained C++17 binary.

**Highlights**

- **No permission prompts** — it never interrupts to ask. Its reach is bounded by
  design instead: run it in a folder and it stays there, and it only runs the
  commands you configured beforehand.
- **Multiple providers** — Claude, any OpenAI-compatible endpoint (vLLM,
  llama.cpp, LM Studio, OpenAI itself), or Gemini. Name as many as you like in
  one config, including two local servers speaking the same API, and switch with
  `--provider`. The API key is read from an environment variable or config.
- **File tools** — the model can view, create, and edit files and search the
  tree, confined to the directory you launch it in (sandboxed: no escaping via
  `..`, absolute paths, or symlinks).
- **Allow-listed commands** — `run_command` only runs commands you've explicitly
  added (with optional `%1` / `%p1` placeholders); it is never a general shell.
- **Three-scope config** — system / global / project, with git-style precedence.
- **Self-contained** — one binary; the shared tapto code (libtapto) and its
  dependencies (nlohmann/json, cpp-httplib, OpenSSL) are fetched at build
  time, each pinned to a version.

Licensed under the Apache License 2.0.

## Build

Requires CMake 3.16+ and a C++17 compiler (MSVC, gcc, or clang).

```sh
cmake -S . -B build
cmake --build build --config Release
```

The binary is produced at `build/tapto-code` (Linux) or
`build/Release/tapto-code.exe` (Windows / MSVC).

Tests are plain executables with assertions of their own — nothing to fetch or
install:

```sh
ctest --test-dir build --output-on-failure
```

### libtapto

The code every tapto program shares — the config store and secret resolver,
provider resolution, and the three provider clients (Claude, OpenAI-compatible,
Gemini) with the agent loop inside — is one static library, **libtapto**,
fetched at a pinned tag from [its own repository](https://github.com/centlakestefan/libtapto)
and shared with tapto-word, tapto-vnc and their siblings; a fix lands there once
and each program takes it by bumping its pin. What is this program's own: the tool table (`src/tools.cpp`), the
allow-listed commands, the CLI and chat loop, and `src/ui.cpp`, which gives the
`tapto::ui` functions the library declares their terminal bodies.

The library's unit tests run under `ctest` alongside this program's.

The pin is `PIN` in the `tapto_pin(libtapto ...)` call in `CMakeLists.txt`
([tapto-cmake](https://github.com/centlakestefan/tapto-cmake)); an existing build
folder follows it when it moves. To work on libtapto and tapto-code together,
point the build at your checkouts:

```sh
cmake -S . -B build -DTAPTO_SIBLINGS=C:/proj   # uses C:/proj/libtapto and C:/proj/tapto-cmake
```

The configure step says how far the checkout is from the pin, and warns when it
lacks the pinned commit. `-DLIBTAPTO_TAG=main` builds an unreleased library
instead, and `-DTAPTO_PIN_STRICT=ON` refuses anything but the pin.

### Dependencies

Pinned by libtapto and fetched automatically at configure time
via CMake `FetchContent` (needs git + network on the first configure):

- [nlohmann/json](https://github.com/nlohmann/json) `v3.11.3` — JSON.
- [cpp-httplib](https://github.com/yhirose/cpp-httplib) `v0.15.3` — HTTP client
  used by the provider clients to talk to the chat APIs.

**OpenSSL is required** (the provider APIs are HTTPS). It must be installed and
findable by CMake. On Linux install your distro's `libssl-dev` /
`openssl-devel`. On Windows/MSVC, if it isn't auto-detected, point CMake at it:

```sh
cmake -S . -B build -DOPENSSL_ROOT_DIR=C:/path/to/openssl
```

## Config

Three scopes, in increasing order of precedence:

| Scope    | Flag       | Location                                              |
| -------- | ---------- | ---------------------------------------------------- |
| system   | `--system` | `%PROGRAMDATA%\tapto\config` / `/etc/tapto/config` |
| global   | `--global` | `~/.tapto/config` (user home)                     |
| local    | `--local`  | per-folder, stored centrally at `~/.tapto/projects/<folder>/config` |

When reading, **local overrides global overrides system**. Writes default to
the **local** scope; pass `--global` or `--system` to target another scope.

A fourth, read-only scope sits above all three: **policy**, what an
organization mandates. See [Enterprise policy](#enterprise-policy) below.

Local (project) settings are stored **centrally**, keyed by the working
directory, under `~/.tapto/projects/` — not inside the project folder. So
nothing is written into your repo, and cloning a repo can't bring its own config
or runnable commands with it.

### Examples

```sh
tapto-code --global config set claude-api-key sk_ant_xx23982932
tapto-code config set max-output-tokens 32000   # writes to this folder's local config
tapto-code config get claude-api-key      # effective value across scopes
tapto-code config list                    # all effective values
tapto-code config list --show-origin      # prefix each entry with its scope
tapto-code --global config list           # only the global scope
tapto-code config unset model             # remove from local
```

### Enterprise policy

An administrator can fix any config key for every user, and confine which
providers they may use, through Group Policy. A key set by policy overrides
every user scope, `config set` refuses to change it, and `config list
--show-origin` shows it as `policy`. A key the policy does not set is left to
the user, so a policy can be as narrow as one locked endpoint or as wide as the
whole configuration.

Where policy is read from:

| Platform | Source                                                          |
| -------- | --------------------------------------------------------------- |
| Windows  | `HKLM\SOFTWARE\Policies\Centlake\tapto` (machine, wins) and `HKCU\...\tapto` |
| others   | `/etc/tapto/policy`, same `key = value` format as the config file |

Value names are the config keys, verbatim. Strings are taken as they are, a
DWORD becomes its decimal text (so a boolean is `1`/`0`), and a multi-string or
an ADMX list subkey becomes one comma-separated value. Two subkeys are special:
`settings` holds free-form keys read as if they sat in the parent (it is where
the template's *Additional settings* list writes), and `commands` is the
organization's command allow-list, described below. Windows lets only
administrators write under `SOFTWARE\Policies` and Group Policy re-applies it
on every refresh, which is why the registry is used rather than a file under
`ProgramData`; the `--system` file remains the place for defaults users may
override.

`admx/tapto.admx` and `admx/en-US/tapto.adml` are the Group Policy template.
Copy them into `%SystemRoot%\PolicyDefinitions` (or the domain's Central
Store) and the settings appear under *Administrative Templates > Centlake >
tapto*; Intune takes the same files through ADMX ingestion. The template covers
the default provider, a `work` provider block, request limits, the
restrictions below, the command allow-list and script folder, and a free-form name/value list for
every other key.

Six keys exist only as policy:

```
allowed-providers = work, review    # the only names --provider or `provider =` may use
allow-user-providers = 0            # only blocks the policy itself defines are usable
allow-user-commands = 0             # only commands the policy defines may be run or added
script-folder = D:\Tools\tapto     # the machine's script folder (an absolute path)
allowed-plugins = image, jira       # the only plugins that may be loaded
allow-user-plugins = 0              # only the plugins the policy's own plugin.<name> load
```

Confinement holds only when the policy also fixes where a permitted block
points. With either provider restriction set, a `-provider-url` from a user
scope is refused: the endpoint of a permitted provider is the policy's, or the
vendor's default. The template makes the work block's URL a required field for
the same reason; a policy written by hand should set it too.

A policy can also allow-list commands for everyone: on Windows the values of
the `commands` subkey (the template's *Allow-listed commands* setting), name =
command line; elsewhere the file `/etc/tapto/policy-commands`, in the same
format as a commands store. They merge above the user's own commands, so a name
the policy defines cannot be redefined, and `command list` shows them with the
scope `policy`. With `allow-user-commands = 0` they are the only commands the
agent can run, apart from the built-ins. Commands are never run through a
shell, so a command line that needs one goes into a script in the machine's
script folder (`%ProgramFiles%\Centlake\tapto\scripts` unless
`script-folder` names another), which must be writable by administrators only;
see [Scripts](#scripts).

**Never put an API key in a policy**: Group Policy objects are readable by
every account in the domain. Set `work-api-key` to a reference instead
(`wincred:tapto/work`, `env:WORK_AI_KEY`, `cmd:...`, see above) and distribute
the credential separately, or point `work-provider-url` at a gateway that
authenticates the user.

Every request tapto-code sends names it in the `User-Agent` header, as
`tapto-code/<version> (<commit>; <os>)`, for example
`tapto-code/1.2.0 (v1.2.0; windows)`. A gateway in front of the provider
(LiteLLM, for one) can log it to see which versions are in use, or refuse a
version that is too old: tapto-code shows the gateway's error message to the
user, and does not retry a 4xx. Versions before 1.1.0 send no header of their
own, so a rule that requires `tapto-code/` in the header turns those away too.
The header is set by the client, so it tells you which version an honest client
is running; it is not an access control.

```sh
tapto-code --policy config list      # what the policy sets, and nothing else
tapto-code config list --show-origin # policy entries are marked "policy"
tapto-code --policy command list     # the commands the policy allow-lists
```

## Chat

Running `tapto-code` with no subcommand starts an interactive chat with the
configured AI provider (chat is the default action); `--provider <name>` picks a
different one for this session.
It prints a `>` prompt, reads a line, sends it to the provider, prints the
reply, and repeats. Type `/exit` (or just `exit`, or Ctrl-D) to quit. The time you sent a
prompt shows dimmed at the right of its line, and the time the reply was
done at the right of the reply's last line, so you can see how long a turn
took.

In-session slash commands: `/clear` (reset the conversation — useful to recover
after filling the model's context window), `/compact`, `/env`,
`/list-commands`, `/add-command <name> <command...>`, `/resume`, and the
folder commands below. Typing `/` opens a menu of them under the prompt,
narrowed as you type: Up and Down choose, Tab fills the name in, and ESC closes
the menu. Enter fills in the chosen name too, and runs the command only once
its whole name is there, so a partly typed `/c` never runs `/clear`; a command
that needs arguments is filled in for you to add them. `/help` lists the same
commands, the loaded plugins' included.

While the model works, the status line counts how long the request (or the
tool) has run, beside what it shows already: `Thinking... (412 chars) · 45s`.
`status-elapsed = false` turns the count off. The `metrics` plugin (below) adds
the model server's load to the same line.

**Multi-line prompts.** End a line in a backslash and press Enter to keep the
prompt going on the next line (as in a shell); press Enter on a line without
one to send it. Most terminals send Shift-Enter as plain Enter, so the
backslash is the way to type a line break into a message. A line ending in a
Windows path (`C:\temp\`, `\\server\share\`) is sent as it is: there the
backslash belongs to the path. Pasted text keeps its own line breaks, and is
sent as one message.

**Editing the prompt.** The arrow keys, Home, End and Delete work as usual, and
Ctrl-Left and Ctrl-Right move by the word. Up and Down recall earlier prompts;
what you were typing comes back when you return to it. The shell keys work
too: Ctrl-A and Ctrl-E go to the start and end, Ctrl-B and Ctrl-F move by a
character, Ctrl-K deletes to the end of the line, Ctrl-U to its start, Ctrl-W
the word before the cursor, and Ctrl-Y puts back what was deleted last. Tab
completes a `/` command or a folder path; when it cannot complete any further,
it lists the matches below the line. ESC clears what you have typed (or, while
the command menu shows, closes it).

**Resuming a conversation.** After every turn the conversation is saved to
`session.json` beside the folder's local config (under `~/.tapto/projects`,
never in the project; `/env` shows the path). If a chat ends by accident —
Ctrl-C, a closed window — start `tapto-code --resume` in the same folder, or
type `/resume`, to continue it (if you already started typing, `/resume` still
brings back the conversation that was saved when the session started). The folders granted with
`/add-folder` come back with it, and a prompt that was still being answered is
printed so you can send it again; the work the model did on that last turn is
in your files but not in the conversation. A new conversation replaces the
saved one with its first turn. Resuming prints about a screenful of the end of
the conversation, so you can see where you left off.

`/resume` also undoes `/clear`: the cleared conversation is set aside, and
stays on disk until your next turn, so `--resume` brings it back too. When a
conversation is already under way, `/resume` sets that one aside instead of
dropping it, and a second `/resume` switches back. The history is in the
provider's own format, so it resumes only with a provider of the same type
(claude, openai or gemini). The file holds whatever the model read, as the
trace file does.

**Headless: one prompt from a script.** `tapto-code --headless "<prompt>"`
runs the prompt as one turn and exits, without the banner or the `>` prompt.
The reply goes to stdout as plain text, without the Markdown styling; each
tool call, the chain of thought (when `print-cot` is on) and any notice go to
stderr, one line each, without colors when stderr is redirected. The exit code
is 0 when the turn was answered, 1 when it failed (the provider could not be
reached, a request was refused) and 2 for a usage or configuration error.
`--headless -` reads the prompt from stdin, so a longer one can come from a
file: `tapto-code --headless - < task.md > answer.md`.

Nothing is asked along the way: there is no first-run setup, so the provider
and its key must be configured already, and ESC does not stop the turn
(Ctrl-C ends the program). The model works with the same tools, commands,
folders and plugins as in a chat started in that folder. A headless run neither
reads nor replaces the folder's saved conversation, unless `--resume` is
given: then it continues that conversation and saves the turn into it, so a
script can hold a conversation over several runs, and `tapto-code --resume`
picks it up interactively afterwards.

```sh
tapto-code --headless "Summarize the changes in CHANGELOG.md since 1.2"
{ echo "Review this diff for bugs:"; git diff; } | tapto-code --headless -
```

**The model's memory.** With the memory plugin (`plugin.memory = rw` in the
config, or `/add-plugin memory rw`), the model keeps notes about the project in
a folder of its own, `~/.tapto/projects/<folder>/plugins/memory/`, which it
knows as `@memory`: decisions you made, conventions, where things live, where
the work stands. `memory.md` is the index, and its first 50 lines are shown to
the model at the start of every session in that folder, as its own notes and
not as instructions; it reads the rest, and any other note it keeps there, when
the index says it is worth it. Only its file editor writes there, never a
command, and nothing outside the folder is reachable through it; loaded `ro`,
the model reads its notes but does not change them. Open the folder to see or
correct what it remembered. Notes from before 1.3.0, in
`~/.tapto/projects/<folder>/memory/`, move there the first time.

**Long command output.** When a command prints more than about 16 KB, the model
gets its first and last lines and a note saying which lines were left out and
where the whole output is: a file in this session's own folder, which the model
knows as `@tmp` (`~/.tapto/projects/<folder>/tmp/<session>/`). It reads or
searches the rest there as it needs. The model can read `@tmp` but nothing can
write to it, and the folder is removed when the session ends (after a crash,
when the next session in that folder starts).

**Reading beyond the working directory.** The file tools are confined to the
directory tapto-code was started in. To let the model read something else — a
library the project depends on, a sibling repository — grant it read-only:

```
/add-folder C:\proj\libfoo          read-only
/add-folder C:\proj\libfoo rw       read-write
/list-folders
/remove-folder libfoo
```

The model has four tools for this — `list_folders`, `list_files`, `read_file`
and `search_files` — that list, read and search under the working directory
and the granted roots and nothing else; they cannot create or change a file.
They are there from the start, so a grant does not change the tools, and a
grant in the middle of a conversation is told to the model in a note ahead of
your next prompt rather than in a new system prompt. Both open every request,
so the provider's cache of the conversation so far is kept: a local server
does not have to read a long conversation again because a folder was added. Files are addressed as `<label>/<relative path>`, where
the label is the folder's last path component (shown on grant and by
`/list-folders`); a path without a label is relative to the working directory,
as it is for every other tool.

`/list-folders` always starts with the working directory — the folder
tapto-code was started in — marked as such. It is not a grant:
`/remove-folder` refuses it, and it cannot be made read-only.

The working-directory tools reach into granted folders too, as
`<label>/<path>` or by absolute path, by one rule: a read is allowed anywhere
granted, a write only where the grant is `rw`. So the editor's `view`,
`find_files` and the built-in `cat`, `ls`, `head`, `tail`, `wc` and `tree`
work under any grant, whichever spelling the model picks; `create`,
`str_replace` and `insert` need `rw`, with the same refusal of anything under
`.git`; and an allow-listed shell command may run with its `cwd` in an `rw`
folder, never a read-only one — letting the model edit a folder and letting
it run the project's build there is the same trust. A subfolder of the working
directory with the same name as a label wins over the label. Granting a folder
again with a different mode changes the mode.

A grant lasts for the session. The read-only commands exist in tapto-word too.

**Plugins.** Tools beyond the core come as plugins: modules installed with
tapto-code and loaded only from its own plugin folder, `plugins` beside
`tapto-code.exe` on Windows and `/usr/lib/tapto-code/plugins` from the Linux
packages (in a build tree, `plugins` beside the binary). Loading one
gives the model its tools for the session:

```
/add-plugin jira          read-only: only the tools that read
/add-plugin jira rw       also the tools that change things
/list-plugins
/remove-plugin jira
```

These last for the session. `/add-plugin jira --project` (or `--global`) also
loads it at every start, in this project or everywhere, and `/remove-plugin
jira --project` stops that again: where your global config loads the plugin,
it writes `plugin.jira = off` to the project's.

A plugin loaded read-only does not offer its writing tools at all; loading it
again with `rw` adds them. Its tools are named `<plugin>_...`, and a path a
tool takes goes through the same rules as the editor's before the plugin sees
it, so a plugin reaches only what the model could reach anyway. The plugins of
a session come back with `/resume`.

To load a plugin at every start, give it a line of its own in the config, with
whatever comment you want above it:

```
# Notes the model keeps per project, in @memory.
plugin.memory = rw

# Jira read-only: search and read issues, change nothing.
plugin.jira = ro
```

The value is `ro`, `rw` or `off`. Like any key, a project's value wins over
yours, so `tapto-code config set plugin.jira off` in a project turns off one
your global config loads there. `config set` refuses a plugin that is not
installed (except for `off`). A Release build on Windows loads only a
plugin signed with the certificate that signed tapto-code itself. A plugin may
keep a folder of its own per project, `~/.tapto/projects/<folder>/plugins/<plugin>/`,
which the model knows as `@<plugin>` and reaches with its file editor, read-only
unless the plugin is loaded `rw`; `/remove-plugin` takes it away again and
leaves its files where they are.

**Skills.** With `/add-plugin skills` (or `plugin.skills = ro`), the model gets
the skills in `~/.tapto/plugins/skills/`, which it knows as `@skills` and reads
but never writes. A skill is a folder with a `SKILL.md` in it, the layout of
Anthropic's skills, with any other files it needs beside it; or a single `.md`
file. Its front matter names it and says when to use it:

```
---
name: release-notes
description: Write the release notes for a version from its commits.
---
```

The system prompt lists every skill by name and description (a file without
front matter is listed by its first line), and the model reads the one a task
calls for. A command a skill mentions still runs only if it is allow-listed.
`tapto-code --global config set skills-folder <absolute path>` uses another
folder; set by policy, it points everyone at the organization's. Skills are
never read from the project, so a cloned repository cannot add any.

A plugin's settings are config keys named after it, which `config set`
accepts while the plugin is installed. The `jira` plugin needs two:

```
tapto-code --global config set jira-url https://jira.example.com/jira
tapto-code --global config set jira-api-token wincred:jira   # or env:JIRA_API_TOKEN
```

and takes `jira-email` (Atlassian Cloud, which authenticates with email and
token), `jira-project` (the project the model assumes when you name none) and
`jira-api-version` (`2` for Jira Data Center, default `3`). Settings are read
when the plugin is loaded, so after changing them `/remove-plugin jira` and
`/add-plugin jira` again. Loaded read-only it searches and reads issues;
`rw` adds creating, updating, commenting on and transitioning them.

**MCP servers.** The `mcp` plugin offers the tools of
[Model Context Protocol](https://modelcontextprotocol.io) servers. It reads
them from `~/.tapto/plugins/mcp/servers.json`, a JSON file in the layout other
MCP clients use. The model cannot read that file, and it is never taken from
the project, so a cloned repository cannot start programs.
`config set mcp-servers <absolute path>` uses another file; set by policy, it
fixes the list for everyone.

```json
{"mcpServers": {
  "github": {"command": "npx", "args": ["-y", "@modelcontextprotocol/server-github"],
             "env": {"GITHUB_PERSONAL_ACCESS_TOKEN": "wincred:github"}},
  "docs":   {"url": "https://docs.example.com/mcp", "bearer": "env:DOCS_TOKEN",
             "readOnly": "all", "tools": ["search", "fetch"]}
}}
```

A server with a `command` is started by tapto-code and spoken to over its
standard input and output; the command is looked up in `PATH`, never in the
project. One with a `url` is reached over Streamable HTTP, `https` unless it is
on this machine. Each value in `env` and `headers`, and `bearer` (sent as
`Authorization: Bearer ...`), may be an `env:`, `cmd:` or `wincred:` reference
instead of the secret itself. A server's tools are named
`mcp_<server>_<tool>`. Loaded read-only, the plugin offers only the tools a
server marks read-only; `"readOnly": "all"`, `"none"` or a list of tool names
says otherwise for that server, `"tools"` offers only those listed,
`"timeout"` is the seconds a call may take (`mcp-timeout`, default 120), and
`"disabled": true` leaves it out. The servers start when the plugin is loaded,
and the file is watched: save it during a session and, before your next
message goes to the model, the servers you added or changed start and those
you took out stop, while the rest keep running (a file saved half-written
leaves them all as they were). The system prompt names each server and says
so when one would not start, and a local server that exits is started again
on its next call.

```
/mcp list                 each server, its tools, or why it has none
/mcp login <server>       log in to a server that asks for it, in your browser
/mcp logout <server>      forget that login (the server revokes it, if it can)
/mcp reload               restart every server, changed or not
```

A remote server that asks for a login (OAuth, as the MCP specification
describes it) has no tools until you run `/mcp login <server>`: your browser
opens at the server's login page (ESC gives up), and once you have logged in
its tools are there. The login is kept in Windows Credential Manager
(elsewhere in a file only you can read, `~/.tapto/plugin-secrets/mcp.json`)
and renewed by itself, so you log in again only when the server stops
accepting it; the model tells you when that happens. A server with its own
`bearer` or `Authorization` header is never logged in to.

**Crash dumps (Windows).** With `/add-plugin windebug` the model opens a crash
dump, a user-mode one (`.dmp`, as Windows Error Reporting leaves them in
`%LOCALAPPDATA%\CrashDumps`) or a kernel one (`MEMORY.DMP`, the minidumps in
`C:\Windows\Minidump`), in the Windows debugger engine, the engine of WinDbg,
and examines it with WinDbg's commands: `!analyze -v`, `k`, `lm`, `dt`, `.ecxr`,
`!process`, `!thread` and the rest. Ask it why a program crashed, and point it
at the dump and the source.

```
windebug_open     opens a dump (one at a time) and says what it is
windebug_command  runs debugger commands on it
windebug_close    closes it
```

Only commands that read the dump run: stacks, threads, memory, types,
modules, symbols, registers, expressions and a list of extension commands.
Anything that runs a program or code (`.shell`, `!!`, `.load`, scripts), writes
a file (`.dump`, `.writemem`, `.logopen`), reads one past the folder rules
(`.readmem`, `.opendump`), starts live debugging (`.create`, `.attach`) or
reaches all of those (`dx`, aliases, `.foreach`) is refused before the engine
sees it, and the engine itself is set to refuse shell and execution commands.
`windebug-allow-commands` names more commands to allow (`windebug-allow-commands = dx`),
at your own risk. ESC stops a command partway through.

The engine is found in this order: `windebug-path`, a folder with `dbgeng.dll`;
the Debugging Tools for Windows (a feature of the Windows SDK installer); the
engine that comes with tapto-code, in `plugins\windebug-engine`; and Windows' own,
in System32, which reads a dump but neither downloads symbols nor has
`!analyze`. The one that comes with tapto-code is Microsoft's redistributable
engine: it downloads symbols and reads stacks, locals, memory and types, but
has no extension commands, so no `!analyze` and few of the kernel ones
(`!process`, `!thread`). For those, install the Debugging Tools for Windows,
and tapto-code uses them instead. The WinDbg app from the Store cannot be used directly,
since Windows lets no other program load its files, but a copy of its `amd64`
folder can, through `windebug-path`. Symbols come from `windebug-symbol-path`, else
`_NT_SYMBOL_PATH`, else Microsoft's symbol server through a cache in
`%LOCALAPPDATA%\tapto\symbols`; downloading them sends the names of the
dump's modules to that server, as any debugger does. The engine's extension
gallery, which would download extensions, is turned off.

**The model server's load.** With `/add-plugin metrics` (or `plugin.metrics =
ro`) the status line shows, while the model works, what the model server says
of its load: the tokens per second it generates, how many requests it is
serving (`users`), any that wait in its queue, and how full its cache is:
`Thinking... · 45s · 27 tok/s · 1 user · cache 63%`. It reads the server's own
Prometheus metrics, vLLM's or llama.cpp's, at the URL `metrics-url` names:

```
tapto-code --global config set metrics-url http://gpu-box:8000/metrics
```

With providers on different servers, name each one's:

```
tapto-code --global config set metrics-url "qwen38=http://gpu02:8000/metrics, qwen4=http://gpu03:8000/metrics"
```

That is the server's own address, not the provider URL: a gateway in front of
it (LiteLLM) has no such numbers. The numbers are the whole server's, other
users' requests included. They are fetched every two seconds while the model
works, and not at all between turns; a server that does not answer leaves the
line as it was.

**Your own rules.** With `/add-plugin rules` (or `plugin.rules = ro`) the
model gets your rules for how it works in the system prompt, in every
project: the coding standard it keeps getting wrong, the shared module it
should use. When it gets something wrong, ask it to put the lesson in one
sentence, and add that:

```
/rules Log with the Trace macro, never printf.
/rules                  lists them, numbered
/rules remove 2         removes rule 2
```

The rules are the `- ` lines of `~/.tapto/plugins/rules/rules.md`, which you
can also edit by hand; the rest of the file goes into the prompt with them. A
rule applies from the next prompt. The model cannot change the file: only you
write your rules, so a file or a command's output can never talk it into
adding one.

**First run:** if no provider/api-key is configured, tapto-code prompts for them
interactively and saves them to the global (`~/.tapto`) config, then starts
the chat. You can also set them manually instead:

```sh
tapto-code --global config set provider claude             # claude | openai | gemini
tapto-code --global config set claude-api-key sk_ant_xx23982932
tapto-code                                                 # starts the chat
```

Chat config keys:

| Key             | Required | Default (per dialect)                               |
| --------------- | -------- | --------------------------------------------------- |
| `provider`      | yes      | `claude` — which provider block to use              |
| `<name>-provider-type` | —  | `claude` / `openai` / `gemini` — the API to speak  |
| `<name>-api-key` | yes     | — or the vendor's environment variable; may be an `env:` / `cmd:` / `wincred:` reference |
| `<name>-provider-url` | no | claude: `https://api.anthropic.com`, openai: `https://api.openai.com`, gemini: `https://generativelanguage.googleapis.com` |
| `<name>-model`  | no       | claude: `claude-sonnet-4-6`, openai: `gpt-4o`, gemini: `gemini-2.0-flash` |
| `<name>-reasoning-effort` | no | unset — sent as `reasoning_effort` by the **openai** dialect only (e.g. `low`, `medium`, `high`); ignored with a warning on other dialects |
| `<name>-stream` | no | unset — this provider's own `stream`, over the unscoped one. A copy of a provider block with `<copy>-stream = true` tries the beta beside the original |
| `<name>-context-window` | no | unset — this provider's own `context-window`, over the unscoped one |
| `max-output-tokens` | no   | `16000` — raise it for long replies (large tables, reports) |
| `max-tool-iterations` | no | `200` — max tool-call rounds per reply before the agent stops |
| `status-elapsed` | no      | `true` — while the model works, the status line counts the seconds the request has run; `false` leaves the count out |
| `connection-timeout` | no  | `30` — seconds to wait for the provider to accept the connection |
| `read-timeout`  | no       | `300` — seconds to wait while the server sends nothing. A streamed reply (`stream`) arrives in pieces, so this is in practice the wait for the first one; unstreamed, it is the whole answer, so raise it for a slow local model (a timeout shorter than the generation retries the same request until the retry budget is spent) |
| `stream`        | no       | `false` — **beta**: `true` shows the reply as it arrives, the chain of thought dimmed and the answer redrawn as Markdown when it is complete, and ESC stops it partway through. With `print-cot` off the reply is not shown until it is complete, and the status line counts the characters received instead: `Thinking... (412 chars)`, then `Writing... (37 chars)`; `false` waits for the whole reply |
| `auto-compact`  | no       | `true` — a conversation that outgrows the model's context window is summarized in the middle of the turn, and the turn goes on from the summary; `false` leaves it to the provider to refuse the request, and to you to type `/compact` |
| `context-window` | no      | unset — the model's context window in tokens, input and reply together. Known, a conversation is summarized before a request would not fit it, and a reply's limit is cut to what the window has left; unknown, only the provider's refusal of a request as too long starts a summary |
| `print-cot`     | no       | `true` — show the model's chain of thought and its text between tool calls; `false` hides them. Only the display: the conversation keeps the chain of thought either way, so `/cot on` shows it later |
| `system-prompt` | no       | built-in prompt — replaces it with a one-line value  |
| `system-prompt-file` | no  | unset — replaces the built-in prompt with a text file's contents (see below) |
| `system-prompt-append` | no | unset — added after the prompt, so project rules don't need a copy of the built-in one |
| `system-prompt-append-file` | no | unset — same, from a text file; added after `system-prompt-append` |
| `trace-file`    | no       | unset — set to a path to enable diagnostic logging  |
| `plugin.<name>` | no       | unset — `ro`, `rw` or `off`: load that plugin at every start, one key per plugin |

### Settings from the chat, and settings for one program

A chat command that changes a setting saves it where it is usually wanted, and
says where it went: `/cot` in your global config, `/effort` and
`/add-command` in the project's. Add `--session` (just this session),
`--project` or `--global` anywhere on the line to choose instead, and `unset`
to remove a setting there, so the next level applies again:

```
/cot off --session        just for now
/cot on --global          from now on, everywhere
/effort high              this project
/effort unset --project   back to what your global config says
/add-command --global build cmake --build build
```

`/cot` or `/effort` alone shows the value in force and where it comes from.
`print-cot` only decides what is shown: the chain of thought is kept in the
conversation either way, so `/cot on` redraws the conversation on the screen
with it, from the first prompt, and `/cot off` redraws it without. A
resumed conversation shows it too.
Folders granted with `/add-folder` are never saved: they last for the session
they were given in.

The config is shared by tapto-code, tapto-word and tapto-vnc. A key written
after a program's name is for that program alone, and wins over the shared
one at the same level:

```
# all three
print-cot = true
# tapto-code only
tapto-code.print-cot = false
tapto-word.plugin.mcp = rw
```

`config set tapto-code.print-cot false` writes one. A chat command changes
the key the value in force came from, so a split you made by hand stays.

### System prompt

The config holds one `key = value` per line, so a prompt longer than a line
goes in a text file:

```sh
tapto-code config set system-prompt-append-file prompt.md   # this project only
tapto-code --global config set system-prompt-file C:/prompts/base.md
```

`system-prompt` or `system-prompt-file` **replaces** the built-in prompt, which
is what tells the model how to find and run the allow-listed commands; if both
are set, the one from the more specific scope wins, and the file on a tie.
`system-prompt-append` and then `system-prompt-append-file` are **added after**
whichever prompt is in effect, separated by a blank line — usually what you
want for project rules. When the prompt is set by group policy, only the
policy's own append keys are added. A relative path in the local (project) config is
resolved against the folder tapto-code was started in, one in the global or
system config against that config file's folder, and a policy path must be
absolute. A file that is missing, empty or binary is skipped with a warning.

### Naming providers

A provider has a **name** and a **dialect**. The name picks a block of keys and
can be anything; the dialect is one of the three request shapes tapto-code
speaks, named by that block's `-provider-type`. So two local servers that both
expose an OpenAI-compatible API can still be told apart:

```
qwen-provider-type = openai          gemma-provider-type = openai
qwen-provider-url  = http://box:8000 gemma-provider-url  = http://box:8081
qwen-model         = Qwen3-VL-30B    gemma-model         = gemma-3-27b
qwen-api-key       = local           gemma-api-key       = local
```

```sh
tapto-code --provider gemma          # or 'provider = gemma' as the default
```

`claude`, `openai` and `gemini` need no block at all — used as a name, each
means its own dialect with that vendor's defaults. Asking for a name the store
does not define lists the ones it does. The resolved provider, dialect, model and
URL are printed in the startup banner, so a block wired to the wrong dialect
shows up immediately rather than as malformed requests.

The unscoped `model`, `provider-url` and `api-key` apply only to the **default**
provider — the one `provider` names. Otherwise a local endpoint's URL would be
sent to a hosted vendor, or a hosted key to a local server.

An older store using `provider-type = claude` with an unscoped `api-key` and
`model` keeps working: `provider-type` is read as the default provider's name
when `provider` is absent.

The config store is shared with
[tapto-vnc](https://github.com/centlakestefan/tapto-vnc), which reads the same
provider blocks.

**API key resolution:** `<name>-api-key` first, then the vendor's environment
variable — `ANTHROPIC_API_KEY` / `OPENAI_API_KEY` / `GEMINI_API_KEY` — then the
unscoped `api-key` for the default provider. The block's own key wins on purpose:
an environment variable taking precedence would send a real vendor key to
whatever `<name>-provider-url` points at, and a local server will log it. A
server that checks no key still needs one; any non-empty value does.

### Keeping keys out of the config file

An `api-key` value may say **where** the key lives instead of holding it:

| Value | Reads from |
| --- | --- |
| `sk-ant-...` | the value itself |
| `env:ANTHROPIC_API_KEY` | an environment variable |
| `cmd:pass show anthropic` | the first line of a command's output |
| `wincred:tapto/work-claude` | a Windows Credential Manager generic credential |

```sh
tapto-code --global config set work-api-key wincred:tapto/work-claude
cmdkey /generic:tapto/work-claude /user:tapto /pass    # prompts for the key
```

`cmd:` is the general escape hatch — `pass`, `gopass`, `op read op://vault/item`,
`gcloud`, `security find-generic-password`, or a git credential helper all work,
and the store keeps saying which provider uses which secret. The command's stderr
and stdin are left attached to the terminal, so a helper that needs to unlock a
vault can prompt.

`wincred:` reads a **generic** credential, which Windows encrypts under your user
account with DPAPI. That protects the key from a config file that gets backed up,
synced, screen-shared or pasted into an issue — it does *not* protect it from
code running as you, which can read the credential without a prompt. It is the
same trade git's `wincred` credential helper makes. Both blob encodings are
accepted, so credentials written by `cmdkey` or by git's helper are read
correctly.

A reference that fails — variable unset, command non-zero, credential missing —
is a hard error naming the problem. It never falls through to the next source,
because that is how one endpoint ends up being handed another one's key.

Writing a literal key to config (via `config set` or the first-run prompt) prints
a one-time plaintext-storage warning; a reference does not, since storing one is
the remedy. `config list` masks literal keys (e.g. `sk_ant...cdef`) but shows
references in full, as they name a location rather than a secret; use
`config get <name>-api-key` for the raw value.

**Diagnostic logging:** off by default. Set `trace-file` to a path
(`tapto-code config set trace-file ./tapto.log`) to append request/response
diagnostics there; unset it to disable.

If a reply hits the output-token limit it is cut off and marked
`[truncated: hit max output tokens - raise max-output-tokens]`; raise
`max-output-tokens` to allow longer responses.

### Tools

During a chat the model can call these local-filesystem tools (relative to the
directory tapto-code is launched from):

- **`str_replace_based_edit_tool`** — view / create / str_replace / insert.
  Declared as Claude's built-in `text_editor_20250728` for Anthropic, and with
  an explicit JSON schema for OpenAI/Gemini.
- **`find_files`** — find files by wildcard pattern (`*`, `?`), optionally
  grepping their contents.
- **`list_commands`** — list the built-in and allow-listed commands (see below).
- **`run_command`** — run one built-in or allow-listed command by name and
  return its output.

These edit real files on disk. `create` refuses to overwrite an existing file;
`str_replace` requires the target string to be unique.

**Line endings:** files are read and written byte-exact, and `view` shows the
model each line with its CR stripped — so the model composes edits in LF terms
whatever the file uses. Matching therefore treats a line ending as a line
ending: an `old_str` written with `\n` matches CRLF text, and vice versa. Text
written back takes the ending of the text it replaces, so an edit to a Windows
file stays CRLF and a one-line replacement that becomes several lines uses the
file's convention for the new ones. `insert` splices at a byte offset rather
than rebuilding the file, so a file with mixed endings — which a long Windows
history produces — keeps every ending the edit didn't touch. Two occurrences
that differ only in their line endings count as ambiguous and are refused,
since they are indistinguishable in what the model was shown.

**Sandbox:** the file tools (`str_replace_based_edit_tool`, `find_files`) are
confined to the directory tapto-code was started in and its subdirectories. Paths
that resolve outside that subtree — via `..`, an absolute path, or a symlink —
are rejected. Inside the tree, a repository's git directory is read-only: a
writable `config` (`core.fsmonitor`, `core.hooksPath`) or `hooks/` would turn
any allow-listed git command — even `git status` — into arbitrary code
execution. The rule is not the name `.git`: a directory holding `HEAD`,
`objects/` and `refs/` is one, whatever it is called, which covers a linked
worktree, `git init --separate-git-dir`, and a bare repo sitting in the tree.
A symlinked `.git` is caught as written, before the link is resolved. Reading
any of it is still allowed. tapto-code's own folders are read-only in the same
way: `~/.tapto` (settings, every project's commands, saved conversations), the
machine-wide store, the script folders, and any folder named `.tapto`. That
matters when tapto-code is started in your home folder, which contains
`~/.tapto`: otherwise the model could add a command to your list and run it.
The same rules apply to `run_command`: a command's `cwd` and its `%p` path
arguments are refused there too (the read-only built-ins may still be pointed
at them).

**What the sandbox does not cover:** allow-listing a command that runs files
from the tree — `make`, `npm run build`, `cmake`, a test runner — gives the
model arbitrary code execution in that tree, because it can edit the
`Makefile`, `package.json` or `conftest.py` that command reads. That is the
trust you grant by allow-listing a build, and no path rule can take it back.
Hooks a repository keeps in the worktree rather than in the git directory
(`core.hooksPath`, husky's `.husky/`) are ordinary editable files for the same
reason.

## Commands

### Built-in commands (always available)

`run_command` ships a small set of read-only, cross-platform utilities
implemented in-process (no shell), so they work everywhere — including on pure
Windows, where these don't otherwise exist. They resolve paths inside the
sandbox and never shell out:

| Command | Purpose |
| ------- | ------- |
| `wc [-l\|-w\|-c] <file>` | count lines / words / bytes (all three with no flag) |
| `head [-n N] <file>`     | first N lines (default 10) |
| `tail [-n N] <file>`     | last N lines (default 10) |
| `cat <file>`             | print a file's contents |
| `ls [path]`              | list a directory (default `.`) |
| `tree [path] [-L depth]` | show a directory tree (skips `.git`, `build`, `node_modules`, …) |

These names are reserved — they take precedence over allow-listed commands and
can't be redefined with `command add`.

### Allow-listed commands

`run_command` is **not** a general shell — beyond the built-ins above, the agent
can only run commands you have explicitly allow-listed. Commands are stored per scope (system / global /
local, same precedence as config); local commands live in the central
per-folder store (not in the repo), so a cloned project can't ship runnable
commands. An organization can add commands above all three, and confine the
agent to them, through [policy](#enterprise-policy). Managed with:

```sh
tapto-code command add build-debug cmake --build build --config Debug
tapto-code --global command add gs git status
tapto-code command list                 # merged, with scope of each
tapto-code command remove build-debug
```

To get started quickly, [`contrib/commands`](contrib/commands) is a curated,
security-conscious starter set (git, npm, cmake, make, bazel, maven, cargo, go,
python, …) you can
copy into your global store — see [contrib/README.md](contrib/README.md).

Everything after the name is captured verbatim as the command line (so flags
like `--config Debug` are part of the command, not parsed by tapto-code). In a
chat the agent discovers them via `list_commands` and runs them via
`run_command` — it can never supply arbitrary shell text, only pick a name.

### Command arguments

A command template may contain positional placeholders `%1`, `%2`, … and `%*`
(all remaining values). The agent fills them via `run_command`'s `args`:

```sh
tapto-code command add commit git commit -m %1
# agent calls run_command{ name: "commit", args: ["fix: handle empty input"] }
```

Quoting is a non-issue by design: a command is never run through a shell. It
is executed as a literal argv vector, so an argument value can contain spaces,
quotes, `&`, `|`, `%`, etc. and is passed through verbatim; nothing is
re-interpreted by a shell.

On Windows, batch wrappers like `npm`, `npx`, and `yarn` are `.cmd` files, and
a `.cmd` or `.bat` only runs under `cmd.exe`, so tapto-code starts those through
it. Because `cmd.exe` re-parses the line, argument values containing `"`, `&`,
`|`, `<`, `>`, `^`, `%` or a newline are refused for those commands rather than
risk being interpreted.

### Which program a command runs

A program named without a path (`nmake`, `git`, `lint-all.cmd`) is looked up
in the [script folders](#scripts), then on `PATH`. The lookup skips every
folder the agent can write to: the working folder and the folders granted
read-write, wherever they appear on `PATH`. The current folder is never
searched. Once found, the program is started by its full path. Without this,
an allow-listed `nmake` could run a `nmake.bat` the agent had just written into
the project, because Windows looks in the current folder first. On Windows a
command may start `.exe`, `.com`, `.bat` and `.cmd` files. The programs a
command starts in turn (a build tool's compiler, a script's tools) get the same
`PATH` with those folders removed. On Windows they also get
`NoDefaultCurrentDirectoryInExePath=1`, so `cmd.exe` stops searching the
current folder too.

A program named with a path (`build/tests`, `./configure`) is taken as written,
relative to the command's `cwd`. That is a file in the project, which the agent
can change, so it carries the same trust as allow-listing a build (see *What
the sandbox does not cover* above).

### Scripts

A command line that needs a shell (a pipe, a redirection, `&&`, a `cmd.exe`
built-in like `dir` or `echo`) cannot be a command. `command add` refuses it,
and a command already stored that way is refused when it runs. Put the command
line in a script instead, and allow-list the script by name:

```bat
:: C:\Program Files\Centlake\tapto\scripts\lint-all.cmd
@echo off
eslint . --format compact 2>&1 | findstr /v /c:"warning"
```

```sh
tapto-code command add lint lint-all.cmd
```

A script runs in the command's `cwd` (the project), not in its own folder. It
should reach files beside it through `%~dp0` (or `$(dirname "$0")`), never by a
relative path, which would resolve inside the project.

Scripts live in one of two folders, searched in this order, before `PATH`:

| Folder | Default | Who writes it |
| ------ | ------- | ------------- |
| the machine's | `%ProgramFiles%\Centlake\tapto\scripts`, `/etc/tapto/scripts` elsewhere; policy `script-folder` moves it | administrators |
| the user's | `~/.tapto/scripts` | the user; searched only while policy allows user commands |

Nothing creates the machine's folder for you: tapto-code installs per user and
cannot write under Program Files. Create it when you deploy the scripts, with
whatever already deploys files to your machines: a Group Policy Preferences
*Folders* and *Files* item, an Intune or SCCM script, or by hand:

```powershell
# elevated
New-Item -ItemType Directory -Force "$env:ProgramFiles\Centlake\tapto\scripts"
Copy-Item .\lint-all.cmd "$env:ProgramFiles\Centlake\tapto\scripts\"
```

A folder made under Program Files inherits its permissions (users may read and
run, only administrators may change), which is exactly what tapto-code
requires. A standard user cannot create it there either, so until you do, it
simply does not exist and is skipped.

The agent can never write to either folder, even when tapto-code is started in
a folder that contains them. The machine's folder speaks for the organization,
so tapto-code also checks that the user cannot change it. A script there is
refused if the folder or the script is writable by the account tapto-code runs
as, unless tapto-code runs elevated (or as root), since that account can
rewrite policy anyway. Elsewhere a script is either executable, in which case
its `#!` line decides how it runs, or a `.sh` file, which runs under `/bin/sh`.

Because values are literal arguments, the model cannot inject extra commands.
Put placeholders only at *data* positions, not where they could become a flag
or subcommand (`git commit -m %1` is fine; `git %1` lets the model choose the
subcommand). Use `--` before a placeholder if a value might start with `-`
(e.g. `rm -- %1`).

**Path arguments (`%p1`):** a `%p`-prefixed placeholder (`%p1`..`%p9`, `%p*`)
marks a path that must stay inside the working-directory sandbox. The value is
resolved the same way as the file tools and the command is refused if it points
outside (via `..`, an absolute path, or a symlink); the resolved absolute path
is substituted. A relative value is resolved against the `cwd` the command runs
in, so it names the same file to the agent and to the process.

```sh
tapto-code command add fmt clang-format -i %p1   # only formats files in-tree
```

**Read-only commands (`--ro`):** a command may do anything, so its `cwd` and
`%p` paths may be in the working directory and in folders granted read-write
(`/add-folder <path> rw`), never in ones granted read-only. A command that only
reads can say so with `--ro`, and then it may use read-only folders too:

```sh
tapto-code command add --ro search grep -rn -- %1 %p*
```

This stores the command line with a `[ro]` mark in front (`search = [ro] grep
-rn -- %1 %p*`), which is also how to write it by hand or in policy. The mark is
your word, not something tapto-code can check: a command that does write,
marked `--ro`, can write in read-only folders. `.git` and tapto-code's own
folders stay refused to every command either way.

## Other commands

```sh
tapto-code version                        # print version info as JSON
```

### File format

Plain `key = value` lines; `#` and `;` begin comments.

```
# tapto-code
provider = claude
claude-api-key = sk_ant_xx23982932
claude-model = claude-sonnet-4-6
```

## Part of TaptoMatic

tapto-code is a small, standalone spin-off of
[TaptoMatic](https://taptomatic.com) — a larger AI-powered development platform
from Centlake Software AB where teams of AI agents collaborate on software
projects under your direction. Where tapto-code is a single-binary CLI you point
at a folder, TaptoMatic is a local platform (web GUI) built around *structured
autonomy*: you set the direction with goals and tasks, and agents do the work.

- **Multi-agent teams** — assemble teams of agents with distinct roles that write
  code in parallel, review each other's work, and retry until a team leader
  approves. A task database with parent/child and dependency relationships keeps
  everything coordinated.
- **Goal-driven development** — define high-level goals; a goal agent tracks
  completion percentage and spawns tasks as needed.
- **Isolated build engines** — a separate build engine compiles and tests your
  code; the Podman engine adds container isolation and disables network access
  during the build/test phases. Polyglot and auto-detected: C/C++ (CMake, Bazel),
  Java (Maven, Gradle), Go, Rust, Python, JavaScript/Node.
- **Built-in Git** — every project has an internal Git repository; agents work in
  isolated Git worktrees and integrate approved changes into the development
  branch. External GitLab connections are supported.
- **Documents with semantic search** — a structured, versioned document store
  (draft → archived) so design docs and requirements stay organized instead of
  scattered as `.md` files. Semantic search uses AI embeddings (VoyageAI, ranked
  by cosine similarity) alongside Groonga full-text keyword search.
- **Chat and MCP** — plan interactively, or drive it from Claude Code and other
  MCP-compatible tools via the built-in MCP server.

Like tapto-code, TaptoMatic runs locally and uses your own provider API keys
(Claude, OpenAI, Gemini, or a local inference server) — your code only leaves
your machine to call those APIs. It's currently in preview; see
[taptomatic.com](https://taptomatic.com).

## License

tapto-code is licensed under the Apache License, Version 2.0 (SPDX:
`Apache-2.0`). See [LICENSE](LICENSE) and [NOTICE](NOTICE).
Copyright 2026 Centlake Software AB.
