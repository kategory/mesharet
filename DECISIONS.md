# mesharet – Architecture Decision Records (DECISIONS)

This document records significant architectural and design decisions for **mesharet**, including the alternatives considered and the rationale behind each choice.

---

## ADR-001: Dual Entry Points (`mesharet` and `mesharet-cli`) Instead of a Single Hybrid Binary

* **Date:** 2026-12-01
* **Status:** Accepted

### Context
`mesharet` must serve both as a desktop GUI / background dictation tool and as a scriptable command-line utility (`stdout`, pipes, headless servers, WSL). On Windows, every PE executable is linked against either `/SUBSYSTEM:WINDOWS` (no console window, detached `stdout`) or `/SUBSYSTEM:CONSOLE` (attached `stdout`, flashes a console window when launched from Explorer).

### Alternatives Considered
1. **Single `/SUBSYSTEM:CONSOLE` binary with `--cli` flag:** Works cleanly in terminals, but flashes an unwanted console window whenever launched via double-click or shortcut on Windows.
2. **Single `/SUBSYSTEM:WINDOWS` binary with `AttachConsole(ATTACH_PARENT_PROCESS)`:** Avoids the console flash in GUI mode, but breaks piping/redirection and causes interleaved prompts in PowerShell/cmd.
3. **Two thin entry-point executables (`mesharet` and `mesharet-cli`) sharing `mesharetCore` (Chosen):** Both executables link against the same static library `mesharetCore`. On Windows, `mesharet.exe` uses `/SUBSYSTEM:WINDOWS` and `mesharet-cli.exe` uses `/SUBSYSTEM:CONSOLE`.

### Decision
Provide two separate executables (`mesharet` and `mesharet-cli`) backed by the shared `mesharetCore` static library. This guarantees native Windows GUI behavior without console flashing while keeping `mesharet-cli` 100% standard-compliant for terminals, scripts, and headless Windows/Linux environments.

---

## ADR-002: OS-Standard User Configuration Paths and `KATEGORY_TEMPORARY` Out-of-Source Directories

* **Date:** 2026-12-01
* **Status:** Accepted

### Context
In the predecessor Python project `Sunshine`, developer settings lived under `~/.nala/` and runtime config under `%APPDATA%\Kategory\sunshine\`. For a public, cross-platform C++23 GitHub project (`mesharet`), configuration paths should follow OS conventions, while build/dist/temp artifacts must stay out of synced project folders whenever `KATEGORY_TEMPORARY` is set.

### Decision
1. **User Configuration:** Use `%APPDATA%\mesharet\` on Windows and `$XDG_CONFIG_HOME/mesharet/` (fallback `~/.config/mesharet/`) on Linux.
2. **Artifacts (`build`, `dist`, `temp`):** Use `<KATEGORY_TEMPORARY>/mesharet/{build,dist,temp}` when `KATEGORY_TEMPORARY` is defined, and fall back to local `./build`, `./dist`, and OS temp / `./temp` (all listed in `.gitignore`) otherwise. Provide matching `CMakePresets.json` pairs (`windows`/`linux` and `windowsLocal`/`linuxLocal`).
