# Linux & WSL2 Setup Quick Reference

Concise, bullet-point guide for setting up and using **mesharet** on **Debian 13 ("trixie")** — either natively or via **WSL2** on Windows 11.

---

## 1. Install Required Packages (Debian 13+ / GCC 14+)

```bash
sudo apt update
sudo apt install -y g++ cmake ninja-build git zenity at-spi2-core clang-format clang-tidy
```

* **`g++`** — GCC 14+ (required for C++23 `<print>` and `<expected>`).
* **`cmake` & `ninja-build`** — Build system and generator used by `CMakePresets.json`.
* **`zenity`** — Graphical dialog utility for Linux GUI notifications (GTK 4 / Wayland & X11).
* **`at-spi2-core`** — Provides the GTK 4 accessibility D-Bus service (`org.a11y.Bus`) so `zenity` runs cleanly without `Gtk-WARNING: Unable to acquire the address of the accessibility bus` messages.
* **`clang-format` & `clang-tidy`** — Code formatting and static analysis tools.

---

## 2. WSL2 Quick Start (Windows 11)

* **Enter Debian from PowerShell / Command Prompt:**
  ```powershell
  wsl -d Debian
  ```
* **Navigate to your Windows repository:**
  WSL mounts Windows drives under `/mnt/<drive>/` (for example, `C:\<your-path>\mesharet` becomes `/mnt/c/<your-path>/mesharet`):
  ```bash
  cd /mnt/c/<your-path>/mesharet
  ```
* **Configure `KATEGORY_TEMPORARY` on native Linux storage (recommended):**
  Building on the Linux ext4 filesystem is much faster than building under `/mnt/c/` and keeps the repository completely free of build artifacts. Add this line to `~/.bashrc`:
  ```bash
  export KATEGORY_TEMPORARY="$HOME/temporary/kategory"
  ```
  Then reload your shell (`source ~/.bashrc`) and create the base folder (`mkdir -p "$KATEGORY_TEMPORARY"`).
* **WSLg Graphics:** Windows 11 automatically bridges both Wayland (`WAYLAND_DISPLAY`) and X11 (`DISPLAY`) onto your Windows desktop — no separate Linux window manager or GNOME installation is needed to test GUI dialogs.

---

## 3. Configure, Build & Test

Use the `linux` preset when `KATEGORY_TEMPORARY` is set (or `linuxLocal` if it is not set; append `Release` for optimized builds, e.g., `linuxRelease`):

```bash
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
```

---

## 4. Run All Three Modes

Assuming the `linux` preset (adjust the path to `./build/linuxLocal/...` if using `linuxLocal`):

* **Graphical mode (X11 / Wayland / WSLg):**
  ```bash
  "$KATEGORY_TEMPORARY/mesharet/build/linux/mesharet"
  ```
* **Headless / terminal fallback** *(unsets display variables to simulate a server without graphics)*:
  ```bash
  env -u DISPLAY -u WAYLAND_DISPLAY "$KATEGORY_TEMPORARY/mesharet/build/linux/mesharet"
  ```
* **CLI entry point:**
  ```bash
  "$KATEGORY_TEMPORARY/mesharet/build/linux/mesharet-cli"
  ```

---

## 5. Static Analysis (Optional)

Run `clang-tidy` against the Linux build's `compile_commands.json`:

```bash
clang-tidy -p "$KATEGORY_TEMPORARY/mesharet/build/linux" --warnings-as-errors='*' platform/linux/linuxNotifier.cpp
```
