# ZedCustomNode (Unreal Engine 5.8+ Editor Plugin)

[中文文档](README_zh.md)

Edit Unreal Material **Custom Nodes** directly in **Zed** with full `clangd` HLSL intelligence (go-to-definition across drives, `View` / `FMaterialPixelParameters` completion, zero spurious errors) and **live `Ctrl+S` sync** back to Unreal Editor.

## Features

- **Edit Code in Zed (Live Sync)**: Available in the Custom Node **Details** panel and **right-click context menu**. Exports the node's `Code` into `<Project>/.shader-lsp/live/*.ush` wrapped with `#ifdef __UE_SHADER_LSP__`, `/Project/_UE_Stub.ush`, `IncludeFilePaths`, `AdditionalDefines`, and auto-inferred parameter types for all connected `Inputs` and `AdditionalOutputs`. Saving (`Ctrl+S`) in Zed immediately syncs back to Unreal and updates the material preview (with Undo support).
- **Open / Create .ush**: Opens the first configured `Include File Paths` entry in Zed, or creates a new `/Project/*.ush` template and binds it cleanly (removing empty `""` entries).
- **Auto-Bootstrap for Any Project**: On first click in any new Unreal project, automatically copies `Resources/ShaderLspTemplate/` into the project and generates project-specific `.shader-lsp/vfs.yaml`, `.clangd` (isolated via `If: PathMatch` so C++ `compile_commands.json` never collides), `Shaders/_UE_Stub.ush`, `Tools/`, and `.zed/tasks.json`.

## Global Setup (Engine-Level Plugin)

1. Ensure Zed's global `settings.json` routes `.usf`/`.ush` to Zed's bundled `clangd` (v23+ with `hlsl.h`):
   ```json
   "file_types": {
     "C++": ["usf", "ush"]
   }
   ```
2. Mount this repo into your UE source engine's developer plugins via NTFS junction:
   ```cmd
   mklink /J "D:\UnrealEngine\Engine\Plugins\Developer\ZedCustomNode" "V:\src\ZedCustomNode"
   ```
   Add `/Engine/Plugins/Developer/ZedCustomNode` to `D:\UnrealEngine\.git\info\exclude` to keep the engine's git status clean.

## Rebuilding (e.g. after updating plugin or upgrading UE)

```powershell
.\Scripts\build_plugin.ps1 -EngineDir "D:\UnrealEngine"
```

## Notes

- When opening a brand-new project with **Live Sync**, no editor restart is required (changes write directly back to the Custom Node's `Code`).
- When creating `Shaders/` for the very first time in a new project and referencing `/Project/*.ush` via `Include File Paths`, restart Unreal Editor once so UE registers the `/Project` virtual shader mount.
- Built `Binaries/` are gitignored; run `Scripts/build_plugin.ps1` after cloning on another machine or upgrading the engine.
- Temporary Live Sync files in `<Project>/.shader-lsp/live/*.ush` are automatically cleaned on Unreal Editor startup and shutdown, and `<Project>/.shader-lsp/.gitignore` (`*`) is created automatically so projects never accidentally commit generated LSP files.
