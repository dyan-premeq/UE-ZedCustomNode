# ZedCustomNode

[中文文档](README_zh.md)

An Unreal Engine Editor plugin for editing Material **Custom Nodes** in **Zed**, pairing `clangd`'s HLSL mode with live save-to-Unreal synchronization.

## What It Does

- **Edit Code in Zed (Live Sync)** *(Custom Node Details panel & right-click menu)*
  - Exports the node's `Code` into `<Project>/.shader-lsp/live/<Asset>_<Node>_<Guid>.ush`, wrapped with `#ifdef __UE_SHADER_LSP__`, `/Project/_UE_Stub.ush`, any configured `IncludeFilePaths` / `AdditionalDefines`, and parameter declarations inferred from connected `Inputs` and `AdditionalOutputs`.
  - Launches Zed at the first editable line below `// === ZED-SYNC-BEGIN ===`.
  - Watches `<Project>/.shader-lsp/live/` via `IDirectoryWatcher`: saving (`Ctrl+S`) in Zed writes the content between `ZED-SYNC-BEGIN` and `ZED-SYNC-END` back to `UMaterialExpressionCustom::Code` and triggers a material preview update (with Unreal Editor Undo support).
- **Open / Create .ush**
  - Opens the first non-empty entry in `Include File Paths` in Zed (creating a starter file if it does not exist yet).
  - If no path is configured, creates `<Project>/Shaders/<Asset>_<Node>.ush`, cleans empty `""` entries from `Include File Paths`, binds `/Project/...`, and opens it in Zed.
- **Per-Project Auto-Bootstrap**
  - On first use in a project, copies `Resources/ShaderLspTemplate/` into the project (without overwriting existing user files) and generates:
    - `<Project>/.shader-lsp/vfs.yaml` — explicit-drive VFS overlay mapping `/Engine/Generated` (ordered before `/Engine`), `/Engine`, `/Project`, and any `<Project>/Plugins/*/Shaders`.
    - `<Project>/.clangd` — scoped to shader extensions (`If: PathMatch: '.*\.(usf|ush|hlsl|hlsli)$'`) with `CompilationDatabase: None` and `Compiler: clang` to stay isolated from C++ `compile_commands.json` workflows; preserves other YAML documents separated by `---`.
    - `<Project>/.shader-lsp/.gitignore` (`*`), `<Project>/Shaders/_UE_Stub.ush`, `<Project>/Tools/` helper scripts, and `<Project>/.zed/tasks.json`.
- **Automatic Stale File Cleanup**
  - Removes stale `<Project>/.shader-lsp/live/*.ush` files on Editor startup and shutdown so leftover files from previous sessions are not mistaken for active live-sync bindings.

## Requirements & Tested Scope

- **Tested environment**: Windows 10/11 (Win64), Unreal Engine **5.8.4** (source build), Visual Studio 2022/MSVC, Zed with its managed **`clangd 23.1.0`** (which ships `lib/clang/23/include/hlsl.h`).
- **Known constraints & limitations**:
  - **Windows-only currently**: Zed binary lookup (`%LOCALAPPDATA%\Programs\Zed\bin\zed.exe` or `zed` in `PATH`), the build script, and explicit-drive VFS generation target Windows. macOS/Linux support has not been implemented or tested.
  - **Engine version coupling**: The bundled stubs in `Resources/ShaderLspTemplate/` (`_UE_Stub.ush`, `EngineGenerated/UniformBuffers/View.ush`, `GeneratedInstancedStereo.ush`) were extracted from UE 5.8.4. Other UE versions or custom engine forks may have different `View` / `FMaterialPixelParameters` fields and require updating those stub files.
  - **Clang HLSL frontend caveats**: Clang's HLSL support is still evolving. `hlsl_clangd_compat.ush` works around specific Clang 23 issues (such as resource template crashes/ambiguities and missing intrinsics), and `.clangd` suppresses a small set of noisy diagnostics (`ovl_ambiguous_call`, `hlsl_unknown_semantic`, `bad_cxx_cast_generic`). Diagnostics may differ across `clangd` versions; older `clangd` builds without `hlsl.h` will not work.

## Setup

### 1. Configure Zed
Add `.usf` and `.ush` to Zed's global `settings.json` (`%APPDATA%\Zed\settings.json` on Windows) so Zed routes them to its built-in `clangd` adapter:
```json
{
  "file_types": {
    "C++": ["usf", "ush"]
  }
}
```
Make sure `lsp.clangd.binary.path` is not overridden to a `clangd` installation that lacks `hlsl.h`.

### 2. Build the Plugin
Built binaries are gitignored. Build against your local Unreal Engine installation using:
```powershell
.\Scripts\build_plugin.ps1 -EngineDir "<UE_ROOT>"
```
`-EngineDir` can be omitted if `UE_ROOT` is set in your environment or a single source build is registered under `HKCU\Software\Epic Games\Unreal Engine\Builds`.

### 3. Install into Unreal Engine
Choose either:
- **Engine-level (available to all projects using that engine)**: Copy or link the repo to `<UE_ROOT>\Engine\Plugins\Developer\ZedCustomNode`:
  ```cmd
  mklink /J "<UE_ROOT>\Engine\Plugins\Developer\ZedCustomNode" "<PATH_TO_REPO>"
  ```
  *(If `<UE_ROOT>` is a Git checkout of Unreal Engine, note that UE's root `.gitignore` includes `!*/`, which overrides `.git/info/exclude` for directories. To hide the junction from `git status`, add `/Engine/Plugins/Developer/ZedCustomNode` to `<UE_ROOT>\.gitignore` alongside `RiderLink`.)*
- **Project-level (single project)**: Copy or link the repo into `<YourProject>\Plugins\ZedCustomNode`.

## Usage Notes

- **Keep sync markers intact**: Only lines between `// === ZED-SYNC-BEGIN ===` and `// === ZED-SYNC-END ===` are written back. After adding or removing Custom Node `Inputs` / `AdditionalOutputs`, click **Edit Code in Zed (Live Sync)** again to refresh the generated parameter wrapper.
- **First-time `/Project` mount**: **Live Sync** works immediately without restarting the editor. If a project did not previously have a `Shaders/` directory and you start referencing `/Project/*.ush` via `Include File Paths`, restart Unreal Editor once so UE registers the `/Project` virtual shader directory at startup.
- **Do not guard stubs with `#ifdef __clang__`**: Unreal's DXC compiler also defines `__clang__`. Always guard LSP-only includes with `#ifdef __UE_SHADER_LSP__`.
- **Recompiling external `.ush` files**: Run the Zed task `UE: Recompile Changed Shaders` (requires Unreal's Python Remote Execution enabled on the project) or press `Ctrl + Shift + .` (`recompileshaders changed`) inside Unreal Editor.
