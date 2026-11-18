# KiCad - PCB EDA Application

Fork of [KiCad](https://www.kicad.org/) with built-in AI Assistant features on branch `ai-assistant-dev`.

## Tech Stack

- **Language**: C++20
- **GUI**: wxWidgets 3.2 (wxMSW on Windows)
- **Build**: CMake 4.3 + Ninja
- **JSON**: nlohmann/json (thirdparty)
- **HTTP**: libcurl via `KICAD_CURL_EASY` wrapper
- **Compilers**: GCC 16.1 (MSYS2 UCRT64 MinGW-w64) or MSVC
- **Platform**: Windows 11 x64 (primary), Linux/macOS supported upstream

## Directory Structure

```
kicad/
├── common/          # Shared code (curl wrapper, settings, base classes)
├── kicad/           # KiCad project manager + AI Assistant dialog
├── pcbnew/          # PCB editor + AI Layout Analysis dialog
│   ├── dialogs/     # Dialog implementations
│   ├── tools/       # Tool actions (board inspection, etc.)
│   └── board.h      # Core BOARD data structure
├── eeschema/        # Schematic editor + AI Schematic Review dialog
│   ├── dialogs/     # Dialog implementations
│   ├── tools/       # Tool actions (sch_inspection, etc.)
│   └── schematic.h  # Core SCHEMATIC data structure
├── include/         # Public headers (board_design_settings, netinfo, etc.)
├── libs/kimath/     # Math library (geometry, polygon conversion)
├── thirdparty/      # Third-party dependencies
└── build-ucrt64/    # Current build directory (MSYS2 UCRT64 Debug)
```

## Build & Install

**Prerequisites**: MSYS2 UCRT64 environment with required packages.

```bash
# Open MSYS2 UCRT64 terminal, then:

# Build specific target
cd /d/kicadorigin/kicad/build-ucrt64
ninja _pcbnew.dll      # PCB editor DLL
ninja _eeschema.dll    # Schematic editor DLL
ninja pcbnew_kiface_objects   # Compile-only (no link)

# Strip + install (debug DLLs are ~4GB, stripped ~70MB)
strip -o /d/kicad-install/bin/_pcbnew.dll pcbnew/_pcbnew.dll
strip -o /d/kicad-install/bin/_eeschema.dll eeschema/_eeschema.dll

# Full install (may fail on missing eeschema.exe — edit cmake_install.cmake to skip)
cmake --install .

# Check and run the verified installation
powershell.exe -NoProfile -File "D:\kicad-install\Launch-KiCad.ps1" -Info
powershell.exe -NoProfile -File "D:\kicad-install\Launch-KiCad.ps1"
```

See `tools/windows/README.md` for deploying the launcher. On this machine,
`D:\kicad-install\current-version.json` selects the verified version; the launcher
configures its matching DLL, stock data, translation, and calculation backend paths.
The older `D:\kicad-install\bin` installation does not contain schematic version history.
Use the launcher and open editors from its project manager. A Git push updates source
files; rebuilding and installing are required before an application change is available.

## Key APIs for AI Features

### PCB (BOARD)
```cpp
// From pcbnew/board.h
aBoard->GetCopperLayerCount()          // Number of copper layers
aBoard->GetLayerName(layerId)          // Layer name string
aBoard->GetLayerType(layerId)          // LAYER_T enum
aBoard->ComputeBoundingBox()           // BOX2I board dimensions
aBoard->GetDesignSettings()            // BOARD_DESIGN_SETTINGS&
aBoard->Footprints()                   // FOOTPRINTS container (ref, value, pads, lib)
aBoard->Tracks()                       // TRACKS container (tracks + vias)
aBoard->Zones()                        // ZONES container
aBoard->GetNetInfo() / BeginNets()     // NETINFO_LIST iteration
aBoard->Markers()                      // DRC markers
pcbIUScale.IUTomm(iu)                  // IU to mm conversion (1 IU = 1 nm in pcbnew)
```

### Schematic (SCHEMATIC)
```cpp
// From eeschema/schematic.h, sch_symbol.h, sch_pin.h
sch.Schematic().Hierarchy()            // SCH_SHEET_LIST (iterate sheets)
sheetPath.LastScreen()                 // SCH_SCREEN for current sheet
screen->Items()                        // EE_RTREE of SCH_ITEMs
sym->GetField(FIELD_T::REFERENCE)      // Reference ("R1", "U1")
sym->GetField(FIELD_T::VALUE)          // Value ("10K", "STM32")
sym->GetPins(&sheetPath)               // Pin list with sheet context
pin->GetDefaultNetName(sheetPath)      // Net name for a pin
pin->GetNumber() / GetName()           // Pin number and name
pin->GetElectricalTypeName()           // Pin type display name
```

## Coding Conventions

- **Style**: clang-format with `_clang-format` config (BasedOnStyle: LLVM)
- **Indentation**: 4 spaces
- **Naming**: UpperCamelCase for classes, snake_case for namespaces, `m_` prefix for members
- **I18N**: All user-facing strings wrapped in `_( "string" )` macro
- **Copyright**: GPL v2 with standard KiCad header block
- **Comments**: Doxygen-style `/** */` for classes and public methods
- **Assertions**: Use `wxCHECK`, `wxASSERT`, `assert()` for invariants
- **Dialogs**: Inherit from `DIALOG_SHIM`, call `finishDialogSettings()` at the end of constructor

## AI Feature Commands (Schematic Review)

Built-in commands in the conversational interface:
- `find <ref>` / `<ref>` — Component details with all pin connections
- `net <name>` — Net connectivity with all connected pins
- `pin <ref> <num>` — Single pin details
- `summary` / `help` — Schematic overview / command list
- Any other input → Sent to LLM API (if configured) with schematic context as system prompt

## Current Branch Status

`ai-assistant-dev` has 9 commits ahead of `master`:
- Built-in AI Assistant dialog in KiCad manager
- PCB AI Layout Analysis with rich context (layers, footprints, nets, vias, zones, DRC)
- Schematic AI Review with conversational interface and LLM API integration
- Pin-level net connectivity extraction
- Crash fix for degenerate chamfered shapes
