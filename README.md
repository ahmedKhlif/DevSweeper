# DevSweeper

![Windows](https://img.shields.io/badge/Windows-10%2B-0078D6?logo=windows)
![C](https://img.shields.io/badge/C-MinGW%20GCC-00599C?logo=c)
![License](https://img.shields.io/badge/License-MIT-green)

**DevSweeper** is a blazing-fast, Windows-native command-line tool that scans your disk for developer junk folders — `node_modules`, `.venv`, `build`, `dist`, `target`, and more — and reclaims gigabytes of wasted space in seconds.

Built in pure C99 with no runtime dependencies, it delivers raw Win32 performance with a polished interactive experience: colored tables, cloud-sync warnings, Git-aware detection, and safe deletion with full logging.

---

## Why DevSweeper?

Every developer accumulates massive cache and dependency folders scattered across projects. GUI cleaners are slow, invasive, and often miss hidden caches. DevSweeper is purpose-built for this:

- **Targeted** — knows exactly which folders are junk across 7+ ecosystems
- **Safe** — blacklists critical system paths; dry-run mode; admin check; deletion logging
- **Fast** — single-threaded Win32 recursive scanner with depth control
- **Smart** — detects Git repos, cloud-sync folders, and project metadata (Node.js `package.json`)
- **Flexible** — interactive menu, batch CLI flags, CSV export, and selective deletion

---

## Supported Junk Folders

| Folder | Ecosystem | Notes |
|--------|-----------|-------|
| `node_modules` | Node.js / JavaScript | Detects `package.json` name & version |
| `.venv` / `venv` | Python (virtualenv) | Both styles covered |
| `__pycache__` | Python | Bytecode cache |
| `target` | Rust / Java (Maven / Gradle) | Build output |
| `.gradle` | Android / Gradle | Global cache |
| `.cargo\registry` | Rust | Crate registry cache |
| `vendor` | Go / PHP (Composer) | Dependency cache |
| `build` | General (CMake, Gradle, etc.) | Build artifacts |
| `dist` | General (Webpack, Vite, etc.) | Bundled output |

---

## Features

- **Multi-Ecosystem Detection** — Scans for 10+ junk folder types across Node.js, Python, Java, Rust, Go, Android, and general build systems
- **Interactive Selection Flow** — Pick specific folders by ID, ranges (e.g., `1-5,8,10-12`), or auto-select all
- **Smart Sorting** — Sort results by size, age, or ecosystem
- **Cloud-Sync Warnings** — Flags junk inside OneDrive, Dropbox, or Google Drive before deletion
- **Git Repository Detection** — Highlights which folders live inside Git repos
- **Node.js Metadata** — Reads `package.json` to show project name and version
- **Age Color-Coding** — Red for old (>180 days), yellow for recent (<30 days), green for fresh
- **Dry-Run Mode** — Simulate deletion without touching anything
- **CSV Export** — Export full scan results for auditing
- **Deletion Logging** — `DevSweeper_log.txt` records every deleted, failed, or skipped folder
- **Protected Path Blacklist** — Automatically skips `Windows`, `Program Files`, `$Recycle.Bin`, and `AppData\Local\Temp`
- **Admin Rights Check** — Warns if running without elevated privileges
- **Debug Logging** — `DevSweeper_debug.log` for troubleshooting crashes
- **Unicode & UTF-8 Safe** — Handles BOM, redirected input, and wide-character paths correctly
- **Depth Control** — Limit recursion depth with `--depth N`
- **Targeted Scanning** — Focus on a single folder type with `--target NAME`

---

## Build

### Prerequisites

- **Windows 10 or later**
- **MinGW-w64 GCC** (e.g., via [MSYS2](https://www.msys2.org/) or [WinLibs](https://winlibs.com/))

### Compile

```powershell
gcc -o DevSweeper.exe DevSweeper.c -Wall -Wextra -pedantic -lole32 -lshell32
```

The binary is a single, dependency-free `DevSweeper.exe`.

---

## Run

### Interactive Mode

```powershell
.\DevSweeper.exe
```

Walk through the prompts: choose scan scope, configure options, review the table, and confirm deletion.

### Dry Run

```powershell
.\DevSweeper.exe --dry-run
```

### Scan a Specific Path

```powershell
.\DevSweeper.exe --dry-run --path "C:\Projects\MyApp"
```

### Target a Single Folder Type

```powershell
.\DevSweeper.exe --dry-run --path "C:\Projects\MyApp" --target node_modules
```

### Scan All Fixed Drives

```powershell
.\DevSweeper.exe --dry-run --auto
```

---

## Command-Line Options

| Option | Description |
|--------|-------------|
| `--dry-run` | Simulate deletion without removing anything |
| `--auto` | Auto-select all found folders after the scan |
| `--export-csv` | Write results to `DevSweeper_results.csv` |
| `--depth N` | Limit recursion depth (default: unlimited) |
| `--path PATH` | Scan a specific root path |
| `--target NAME` | Focus on one target folder name (e.g., `node_modules`) |
| `--help` | Show usage and exit |

---

## Interactive Workflow

1. **Scope** — Choose current folder, enter a path, or scan all fixed/removable drives
2. **Options** — Enable dry-run, CSV export, depth limit, or target filtering
3. **Scan** — Recursive scan with live progress; progress table with size, age, Git flag, cloud-sync warning, and ecosystem
4. **Sort** — Reorder results by size, age, or ecosystem
5. **Select** — Choose folders by ID, ranges (e.g., `1-5,8,10-12`), or `all`
6. **Confirm** — Review selection, then confirm deletion
7. **Report** — Final summary with space freed, timing, and log file locations

---

## Example Output

```
 ___          ___
 |   \ _____ _/ __|_ __ _____ ___ _ __ ___ _ _
 | |) / -_) V / \__ \ V  V / -_) -_) '_ \ -_) '_|
 |___/\___|\_/|___/\_/\_/\___\___| .__/___|_|
                                 |_|

Version  : 2.0.0
Author   : Ahmed Khlif
Tagline  : "Reclaim your disk. Destroy the junk."

[+] Running without Administrator rights.
    Some protected folders may be skipped.

Detected Drives:
  - C:\

Scan all drives? (yes) or enter a specific path (e.g. C:\, Enter = current folder):

Scanning: C:\Projects\MyApp ...

 ID  Ecosystem               Name                 Size       Age   Git  Cloud
 1   Node.js / JavaScript    node_modules         1.2 GB     45     Yes  No
 2   Python (virtualenv)     .venv                340 MB     12     No   No
 3   General (CMake, etc.)   build                89 MB      120    Yes  No

Sort by: (s)ize, (a)ge, (e)cosystem, (n)one [s]:
Select IDs (e.g. 1-3,5) or (a)ll, (q)uit:
```

---

## Test Fixture

The `create_test_files.ps1` script creates a local crash-test tree under `test_crash/` with representative junk folders for validation:

```powershell
.\create_test_files.ps1
```

Then run DevSweeper against it:

```powershell
.\DevSweeper.exe --dry-run --path ".\test_crash"
```

---

## Safety Notes

- **Windows-only** — Uses Win32 APIs (`FindFirstFileW`, `SHFileOperationW`, etc.)
- **Protected paths are blacklisted** — `Windows`, `Program Files`, `$Recycle.Bin`, and `AppData\Local\Temp` are skipped automatically
- **Admin rights recommended** — Without elevation, some system-protected folders may be skipped
- **Deletion is irreversible** — Always run with `--dry-run` first; check `DevSweeper_log.txt` after deletion
- **Cloud-sync warning** — Folders inside OneDrive/Dropbox/Google Drive are flagged; proceed with caution

---

## Project Structure

```
DevSweeper/
├── DevSweeper.c          # Single-file C99 source (~950 lines)
├── DevSweeper.exe        # Compiled binary
├── create_test_files.ps1 # Test fixture generator
├── test_crash/           # Sample junk folders for testing
│   ├── node_modules/
│   ├── .venv/
│   └── build/
├── .gitignore
└── README.md
```

---

## Contributing

Contributions are welcome! Ideas for improvement:

- Support for additional ecosystems (`.m2`, `.nuget`, `Pods`, etc.)
- GUI wrapper (Win32 or Tauri)
- Parallel scanning for large trees
- JSON/XML export formats
- Scheduled scan mode
- Exclusion file support (`.devsweeperignore`)

---

## License

MIT — see [LICENSE](LICENSE) for details.

---

## Author

Built by [Ahmed Khlif](https://github.com/ahmedkhlif).  
*"Reclaim your disk. Destroy the junk."*
