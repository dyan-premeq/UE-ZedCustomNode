# ZedCustomNode

[English README](README.md)

一个用于 **Unreal Engine** 材质编辑器的编辑器插件：支持从 **Custom Node** 一键拉起 **Zed** 编写 HLSL，结合 `clangd` 的 HLSL 模式提供跳转、Hover 与补全，并在保存时自动同步回 Unreal。

---

## 功能简介

- **Edit Code in Zed (Live Sync)**（Custom Node Details 面板 & 节点右键菜单）
  - 将当前节点的 `Code` 导出至 `<Project>/.shader-lsp/live/<资产名>_<节点名>_<Guid>.ush`，并自动包裹 `#ifdef __UE_SHADER_LSP__`、`/Project/_UE_Stub.ush`、节点已配置的 `IncludeFilePaths` / `AdditionalDefines`，以及根据已连线引脚推导出的 `Inputs` 与 `AdditionalOutputs` 参数签名。
  - 拉起 Zed 并将光标定位到 `// === ZED-SYNC-BEGIN ===` 下一行。
  - 通过 `IDirectoryWatcher` 监听 `<Project>/.shader-lsp/live/`：在 Zed 中按 **`Ctrl+S`** 时，自动提取 `ZED-SYNC-BEGIN` 与 `ZED-SYNC-END` 之间的正文写回 `UMaterialExpressionCustom::Code` 并触发材质预览刷新（支持编辑器 `Ctrl+Z` 撤销）。
- **Open / Create .ush**
  - 打开 `Include File Paths` 中第一个非空虚拟路径对应的物理 `.ush`（文件不存在时自动生成基础模板）。
  - 若尚未配置任何路径，自动创建 `<Project>/Shaders/<资产名>_<节点名>.ush`，清理空条目 `""`，绑定 `/Project/...` 并在 Zed 中打开。
- **项目级自动初始化（Auto-Bootstrap）**
  - 在任意项目首次使用时，将 `Resources/ShaderLspTemplate/` 拷贝到项目中（不覆盖已有文件），并按当前项目与引擎路径生成：
    - `<Project>/.shader-lsp/vfs.yaml`：带显式盘符的 VFS Overlay（`/Engine/Generated` 排在 `/Engine` 之前，并自动纳入 `/Project` 及 `<Project>/Plugins/*/Shaders`）。
    - `<Project>/.clangd`：使用 `If: PathMatch: '.*\.(usf|ush|hlsl|hlsli)$'`、`CompilationDatabase: None` 与 `Compiler: clang` 限制作用域，以隔离 C++ 项目的 `compile_commands.json`；更新时保留由 `---` 分隔的其他 YAML 文档段。
    - `<Project>/.shader-lsp/.gitignore`（`*`）、`<Project>/Shaders/_UE_Stub.ush`、`<Project>/Tools/` 辅助脚本与 `<Project>/.zed/tasks.json`。
- **临时文件自动清理**
  - 在 Unreal Editor 启动和关闭时自动清理 `<Project>/.shader-lsp/live/*.ush`，避免旧会话残留文件造成“修改后未同步”的误判。

---

## 测试范围与已知限制

- **已验证环境**：Windows 10/11 (Win64)、Unreal Engine **5.8.4**（源码版）、Visual Studio 2022 / MSVC、Zed 自带托管的 **`clangd 23.1.0`**（附带 `lib/clang/23/include/hlsl.h`）。
- **已知约束**：
  - **目前仅支持 Windows**：Zed 可执行文件查找（`%LOCALAPPDATA%\Programs\Zed\bin\zed.exe` 或 `PATH` 中的 `zed`）、构建脚本以及带盘符的 VFS Overlay 均面向 Windows；macOS / Linux 尚未适配或测试。
  - **与引擎版本存在耦合**：`Resources/ShaderLspTemplate/` 中内置的 Stub（`_UE_Stub.ush`、`EngineGenerated/UniformBuffers/View.ush`、`GeneratedInstancedStereo.ush`）提取自 UE 5.8.4。其他 UE 版本或魔改引擎分支中 `View` / `FMaterialPixelParameters` 字段可能不同，需按对应引擎源码更新 Stub。
  - **Clang HLSL 前端差异**：Clang 的 HLSL 支持仍在持续演进。`hlsl_clangd_compat.ush` 针对 Clang 23 的已知问题（部分资源模板崩溃/重载歧义及缺失内建函数）做了兼容垫片，`.clangd` 也屏蔽了少量高频噪音诊断（`ovl_ambiguous_call`、`hlsl_unknown_semantic`、`bad_cxx_cast_generic`）。不同 `clangd` 版本的诊断行为可能存在差异；缺少 `hlsl.h` 的旧版 `clangd` 无法解析 HLSL。

---

## 安装与配置

### 1. 配置 Zed
在 Zed 全局配置（Windows 默认为 `%APPDATA%\Zed\settings.json`）中添加以下文件类型映射，使 `.usf`/`.ush` 路由至 Zed 内置的 `clangd` 适配器：
```json
{
  "file_types": {
    "C++": ["usf", "ush"]
  }
}
```
请确认未通过 `lsp.clangd.binary.path` 将 `clangd` 指向缺少 `hlsl.h` 的构建版本。

### 2. 编译插件
仓库默认忽略 `Binaries/` 等编译产物。请针对你的本机 UE 目录执行编译脚本：
```powershell
.\Scripts\build_plugin.ps1 -EngineDir "<UE_ROOT>"
```
若已设置环境变量 `UE_ROOT`，或注册表 `HKCU\Software\Epic Games\Unreal Engine\Builds` 中仅注册了一个引擎目录，也可省略 `-EngineDir`。

### 3. 安装到 Unreal Engine
以下两种方式任选其一：
- **引擎级安装（该引擎打开的所有项目均可用）**：将本仓库复制或联接到 `<UE_ROOT>\Engine\Plugins\Developer\ZedCustomNode`：
  ```cmd
  mklink /J "<UE_ROOT>\Engine\Plugins\Developer\ZedCustomNode" "<PATH_TO_REPO>"
  ```
  *(如果 `<UE_ROOT>` 是源码版 Git 仓库，UE 根目录 `.gitignore` 中的 `!*/` 会覆盖 `.git/info/exclude` 对目录的忽略规则；如需在 `git status` 中隐藏该联接，可将 `/Engine/Plugins/Developer/ZedCustomNode` 添加到 `<UE_ROOT>\.gitignore` 的 `RiderLink` 条目附近。)*
- **单项目安装**：将本仓库复制或联接到 `<YourProject>\Plugins\ZedCustomNode`。

---

## 使用注意事项

1. **保留同步标记行**：`.shader-lsp/live/*.ush` 中仅 `// === ZED-SYNC-BEGIN ===` 与 `// === ZED-SYNC-END ===` 之间的内容会回写到 Custom Node；在材质图中增删 `Inputs` / `AdditionalOutputs` 后，重新点击一次 **Edit Code in Zed (Live Sync)** 即可刷新头部参数签名。
2. **首次创建 `Shaders/` 时的重启要求**：使用 **Live Sync** 模式无需重启编辑器；若新项目此前不存在 `Shaders/` 目录，且你要通过 `Include File Paths` 引用 `/Project/*.ush`，需重启一次 Unreal Editor，让引擎在启动阶段注册 `/Project` 虚拟目录。
3. **不要使用 `#ifdef __clang__` 保护 Stub**：Unreal 自带的 DXC 同样会定义 `__clang__`，LSP 专用包含请始终使用 `#ifdef __UE_SHADER_LSP__`。
4. **外置 `.ush` 热重载**：在 Zed 中运行任务 `UE: Recompile Changed Shaders`（需项目启用 UE Python Remote Execution）或在 UE 视口中按 `Ctrl + Shift + .`（`recompileshaders changed`）触发重编。
