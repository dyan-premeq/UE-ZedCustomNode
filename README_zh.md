# ZedCustomNode（Unreal Engine 5.8+ 编辑器插件）

让你可以直接在 **Unreal Engine 材质编辑器的 Custom Node** 里一键拉起 **Zed** 编写 HLSL，享受基于 `clangd` 的完整智能提示（跨盘符定义跳转、`View` / `FMaterialPixelParameters` 补全、零误报红线）以及 **`Ctrl+S` 保存即同步回 UE** 的丝滑体验，同时内存占用远低于 Rider。

[English README](README.md)

---

## 核心功能

- **Edit Code in Zed (Live Sync)**（Details 面板顶部 & Custom Node 右键菜单）
  - 将当前 Custom Node 的 `Code` 导出为 `<Project>/.shader-lsp/live/<材质名>_<节点名>_<Guid>.ush`，并自动包裹 `#ifdef __UE_SHADER_LSP__`、`/Project/_UE_Stub.ush`、节点上配置的 `IncludeFilePaths` / `AdditionalDefines`，以及根据已连线引脚自动推导出的 `Inputs` 与 `AdditionalOutputs` 参数列表。
  - 拉起 Zed 并自动将光标定位到 `// === ZED-SYNC-BEGIN ===` 下一行。
  - 插件后台通过 `IDirectoryWatcher` 监听该文件：在 Zed 里每次按 **`Ctrl+S`**，自动提取 `ZED-SYNC-BEGIN` 与 `ZED-SYNC-END` 之间的纯正文写回 Custom Node 并即时刷新材质预览（支持 `Ctrl+Z` 撤销）。
- **Open / Create .ush**
  - 如果节点已填写 `Include File Paths`（例如 `/Project/MyLib.ush`），一键在 Zed 中打开对应物理文件；如果文件不存在，自动按模板创建。
  - 如果尚未填写，则自动在 `<Project>/Shaders/` 下新建 `.ush` 模板、清理空条目 `""` 并自动绑定到该节点。
- **任意新项目零配置自动自举（Auto-Bootstrap）**
  - 在任意基于该引擎打开的新项目中，首次点击按钮时插件会自动将 `Resources/ShaderLspTemplate/` 铺入项目，并按当前项目与引擎的真实盘符路径生成：
    - `<Project>/.shader-lsp/vfs.yaml`（Windows 跨盘符 VFS Overlay，`Engine/Generated` 严格排在 `Engine` 之前）
    - `<Project>/.clangd`（通过 `If: PathMatch: '.*\.(usf|ush|hlsl|hlsli)$'` + `CompilationDatabase: None` + `Compiler: clang` 严格隔离，与未来 C++ 项目的 `compile_commands.json` 互不冲突；重生成时无损保留其他 YAML 文档段）
    - `<Project>/Shaders/_UE_Stub.ush`
    - `<Project>/Tools/sync_zed_hlsl.py` 与 `reload_ue_shaders.py`
    - `<Project>/.zed/tasks.json`（一键同步配置 / 一键热重载 Shader）
- **僵尸临时文件自动清理 & 防 Git 污染**
  - 插件在 Unreal Editor **启动和关闭**时都会自动清空 `<Project>/.shader-lsp/live/*.ush`，避免重启编辑器后旧临时文件产生“保存不生效”的错觉。
  - 自动生成 `<Project>/.shader-lsp/.gitignore`（内容 `*`），避免误提交临时/生成文件。

---

## 环境要求与全局配置

### 1. Zed 全局设置
在 Zed 全局配置（Windows 默认位于 `%APPDATA%\Zed\settings.json`）中添加：
```json
{
  "file_types": {
    "C++": ["usf", "ush"]
  }
}
```
> **注意**：请保持 Zed 使用其自带托管的 `clangd`（23.1.0+，完整附带 `hlsl.h`），**不要**把 `lsp.clangd.binary.path` 覆盖为缺少 `hlsl.h` 的旧版系统 LLVM。

### 2. 挂载为 UE 引擎级全局插件（推荐）
将本仓库通过 NTFS 目录联接挂载到源码版引擎的 Developer 插件目录，之后所有基于该引擎打开的项目（蓝图/C++ 均可）都会自动加载：
```cmd
mklink /J "D:\UnrealEngine\Engine\Plugins\Developer\ZedCustomNode" "V:\src\ZedCustomNode"
```
如需在 `D:\UnrealEngine` 执行 `git status` 时隐藏该联接目录，可在 `D:\UnrealEngine\.gitignore` 的 `/Engine/Plugins/Developer/RiderLink` 下方追加一行：
```gitignore
/Engine/Plugins/Developer/ZedCustomNode
```

---

## 编译与维护

本仓库的 `.gitignore` 已忽略 `Binaries/`、`Intermediate/` 等构建产物。克隆到新机器、修改插件 C++ 源码或升级 UE 版本后，执行一键编译脚本即可：

```powershell
.\Scripts\build_plugin.ps1 -EngineDir "D:\UnrealEngine"
```

脚本会调用 `RunUAT.bat BuildPlugin` 在短临时路径（规避 Windows 260 字符路径限制）编译 Win64 Editor DLL，并自动将 `Binaries/Win64/` 安装回仓库目录。

---

## 使用说明与注意事项

1. **Live Sync 标记行不要删**：`.shader-lsp/live/*.ush` 中仅 `// === ZED-SYNC-BEGIN ===` 与 `// === ZED-SYNC-END ===` **之间**的内容会回写到 Custom Node；如果在材质图里增删了 `Inputs` / `AdditionalOutputs` 引脚，重新点一次 `Edit Code in Zed (Live Sync)` 即可刷新头部参数签名。
2. **首次创建 `Shaders/` 时的重启提示**：
   - 使用 **Live Sync** 模式不需要重启编辑器（直接回写节点 `Code`）。
   - 如果在新项目里首次通过 `Include File Paths` 引用 `/Project/*.ush`，需重启一次该项目的 Unreal Editor，让 UE 启动时自动注册 `/Project -> <Project>/Shaders` 虚拟路径。
3. **禁止用 `#ifdef __clang__` 隔离 Stub**：UE 自带的 DXC 基于 Clang 分支，同样会定义 `__clang__`；请始终使用本插件配套的 `#ifdef __UE_SHADER_LSP__`。
4. **外置 `.ush` 热重载**：在 Zed 中执行任务 **`UE: Recompile Changed Shaders`**（需项目开启 UE Python Remote Execution）或在 UE 视口按 `Ctrl + Shift + .` 即可热重载修改的 `.ush`。
