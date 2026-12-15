#!/usr/bin/env python3
"""Generate .shader-lsp/vfs.yaml and update the managed HLSL section in .clangd."""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from pathlib import Path

try:
    import winreg
except ImportError:  # pragma: no cover - Windows-only helper
    winreg = None  # type: ignore[assignment]

BEGIN_MARKER = "# BEGIN_UE_HLSL_MANAGED"
END_MARKER = "# END_UE_HLSL_MANAGED"
UE_BUILDS_REG_PATH = r"Software\Epic Games\Unreal Engine\Builds"


def to_posix_abs(path: Path) -> str:
    """Return an absolute path with drive letter and forward slashes."""
    return os.path.abspath(str(path)).replace("\\", "/")


def find_uproject(project_root: Path) -> Path | None:
    """Locate the primary .uproject file in the project root."""
    candidates = sorted(project_root.glob("*.uproject"))
    return candidates[0] if candidates else None


def resolve_engine_root(project_root: Path, engine_override: str | None) -> Path:
    """Resolve the Unreal Engine root via CLI override, .uproject + registry, or fallback."""
    if engine_override:
        return Path(engine_override).resolve()

    uproject_path = find_uproject(project_root)
    association = ""
    if uproject_path and uproject_path.is_file():
        try:
            data = json.loads(uproject_path.read_text(encoding="utf-8-sig"))
            association = str(data.get("EngineAssociation", "")).strip()
        except (OSError, json.JSONDecodeError) as exc:
            print(f"[warn] Failed to parse {uproject_path}: {exc}", file=sys.stderr)

    if association and winreg is not None:
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, UE_BUILDS_REG_PATH) as key:
                value, _ = winreg.QueryValueEx(key, association)
                candidate = Path(str(value))
                if candidate.is_dir():
                    return candidate.resolve()
        except OSError:
            pass

        # Secondary lookup for launcher-installed versioned engines (e.g. "5.8")
        for hive in (winreg.HKEY_LOCAL_MACHINE, winreg.HKEY_CURRENT_USER):
            try:
                reg_path = rf"SOFTWARE\EpicGames\Unreal Engine\{association}"
                with winreg.OpenKey(hive, reg_path) as key:
                    value, _ = winreg.QueryValueEx(key, "InstalledDirectory")
                    candidate = Path(str(value))
                    if candidate.is_dir():
                        return candidate.resolve()
            except OSError:
                continue

    env_root = os.environ.get("UE_ROOT", "").strip()
    if env_root and Path(env_root).is_dir():
        return Path(env_root).resolve()

    raise FileNotFoundError(
        f"Unable to locate Unreal Engine root (association={association!r}). "
        "Pass --engine <path> explicitly."
    )


def collect_vfs_mappings(project_root: Path, engine_root: Path) -> list[tuple[str, str]]:
    """Build ordered (virtual_path, external_path) directory remaps.

    Engine/Generated MUST precede Engine so generated headers override/augment Engine/Shaders.
    """
    lsp_dir = project_root / ".shader-lsp"
    vfs_root = lsp_dir / "vfs"
    vfs_root_posix = to_posix_abs(vfs_root)

    engine_generated = lsp_dir / "EngineGenerated"
    engine_shaders = engine_root / "Engine" / "Shaders"

    if not engine_generated.is_dir():
        raise FileNotFoundError(f"Missing EngineGenerated stubs directory: {engine_generated}")
    if not engine_shaders.is_dir():
        raise FileNotFoundError(f"Missing Unreal Engine Shaders directory: {engine_shaders}")

    mappings: list[tuple[str, str]] = [
        (f"{vfs_root_posix}/Engine/Generated", to_posix_abs(engine_generated)),
        (f"{vfs_root_posix}/Engine", to_posix_abs(engine_shaders)),
    ]

    project_shaders = project_root / "Shaders"
    if project_shaders.is_dir():
        mappings.append((f"{vfs_root_posix}/Project", to_posix_abs(project_shaders)))

    plugins_dir = project_root / "Plugins"
    if plugins_dir.is_dir():
        for plugin_dir in sorted(plugins_dir.iterdir(), key=lambda p: p.name.lower()):
            if not plugin_dir.is_dir():
                continue
            plugin_shaders = plugin_dir / "Shaders"
            if plugin_shaders.is_dir():
                mappings.append(
                    (f"{vfs_root_posix}/Plugin/{plugin_dir.name}", to_posix_abs(plugin_shaders))
                )

    return mappings


def render_vfs_yaml(mappings: list[tuple[str, str]]) -> str:
    """Render LLVM YAML VFS overlay content."""
    lines = [
        "version: 0",
        "case-sensitive: false",
        "use-external-names: true",
        "roots:",
    ]
    for virtual_path, external_path in mappings:
        lines.extend(
            [
                f'  - name: "{virtual_path}"',
                '    type: "directory-remap"',
                f'    external-contents: "{external_path}"',
            ]
        )
    return "\n".join(lines) + "\n"


def render_managed_clangd_block(
    vfs_yaml_path: Path,
    vfs_root_path: Path,
    compat_header_path: Path,
) -> str:
    """Render the managed HLSL clangd configuration block."""
    vfs_yaml_posix = to_posix_abs(vfs_yaml_path)
    vfs_root_posix = to_posix_abs(vfs_root_path)
    compat_posix = to_posix_abs(compat_header_path)

    lines = [
        BEGIN_MARKER,
        "If:",
        r"  PathMatch: '.*\.(usf|ush|hlsl|hlsli)$'",
        "CompileFlags:",
        "  CompilationDatabase: None",
        "  Compiler: clang",
        "  Add:",
        "    - -x",
        "    - hlsl",
        "    - --target=dxil-pc-shadermodel6.5-library",
        "    - -std=hlsl202x",
        "    - -ferror-limit=0",
        "    - -ivfsoverlay",
        f'    - "{vfs_yaml_posix}"',
        f'    - "-I{vfs_root_posix}"',
        "    - -include",
        f'    - "{compat_posix}"',
        "    - -D__UE_SHADER_LSP__=1",
        "    - -DCOMPILER_HLSL=1",
        "    - -DCOMPILER_DXC=1",
        "    - -DSM6_PROFILE=1",
        "    - -DFEATURE_LEVEL=6",
        "    - -DPIXELSHADER=1",
        "    - -DWORKING_COLOR_SPACE_IS_SRGB=1",
        "    - -DWSVECTOR_IS_TILEOFFSET=1",
        "    - -Wno-deprecated-declarations",
        "    - -Wno-deprecated-builtins",
        "    - -Wno-pragma-once-outside-header",
        "Diagnostics:",
        "  UnusedIncludes: None",
        "  Suppress:",
        "    - ovl_ambiguous_call",
        "    - hlsl_unknown_semantic",
        "    - bad_cxx_cast_generic",
        "Completion:",
        "  HeaderInsertion: Never",
        END_MARKER,
    ]
    return "\n".join(lines)


def update_clangd_file(clangd_path: Path, managed_block: str) -> None:
    """Create or update .clangd while losslessly preserving other YAML documents."""
    if not clangd_path.exists():
        clangd_path.write_text(managed_block + "\n", encoding="utf-8", newline="\n")
        return

    existing = clangd_path.read_text(encoding="utf-8-sig")
    if not existing.strip():
        clangd_path.write_text(managed_block + "\n", encoding="utf-8", newline="\n")
        return

    pattern = re.compile(
        rf"^{re.escape(BEGIN_MARKER)}\r?\n.*?^{re.escape(END_MARKER)}[ \t]*",
        re.MULTILINE | re.DOTALL,
    )
    match = pattern.search(existing)
    if match:
        updated = existing[: match.start()] + managed_block + existing[match.end() :]
        if not updated.endswith("\n"):
            updated += "\n"
        clangd_path.write_text(updated, encoding="utf-8", newline="\n")
        return

    # Existing .clangd has custom user config without managed markers: append after a --- separator.
    prefix = existing
    if not prefix.endswith("\n"):
        prefix += "\n"
    stripped_lines = [line.strip() for line in prefix.splitlines() if line.strip()]
    if stripped_lines and stripped_lines[-1] != "---":
        prefix += "---\n"
    updated = prefix + managed_block + "\n"
    clangd_path.write_text(updated, encoding="utf-8", newline="\n")


def main() -> int:
    default_project = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(
        description="Sync Unreal Engine HLSL VFS overlay and .clangd configuration for Zed."
    )
    parser.add_argument(
        "--project",
        default=str(default_project),
        help=f"Path to UE project root (default: {default_project})",
    )
    parser.add_argument(
        "--engine",
        default=None,
        help="Optional override path to Unreal Engine root directory.",
    )
    args = parser.parse_args()

    project_root = Path(args.project).resolve()
    engine_root = resolve_engine_root(project_root, args.engine)

    lsp_dir = project_root / ".shader-lsp"
    lsp_dir.mkdir(parents=True, exist_ok=True)

    compat_header = lsp_dir / "hlsl_clangd_compat.ush"
    if not compat_header.is_file():
        raise FileNotFoundError(f"Missing compat header: {compat_header}")

    mappings = collect_vfs_mappings(project_root, engine_root)
    vfs_yaml_path = lsp_dir / "vfs.yaml"
    vfs_yaml_path.write_text(render_vfs_yaml(mappings), encoding="utf-8", newline="\n")

    clangd_path = project_root / ".clangd"
    managed_block = render_managed_clangd_block(
        vfs_yaml_path=vfs_yaml_path,
        vfs_root_path=lsp_dir / "vfs",
        compat_header_path=compat_header,
    )
    update_clangd_file(clangd_path, managed_block)

    print(f"Project root : {to_posix_abs(project_root)}")
    print(f"Engine root  : {to_posix_abs(engine_root)}")
    print(f"Wrote VFS    : {to_posix_abs(vfs_yaml_path)} ({len(mappings)} mappings)")
    for virtual_path, external_path in mappings:
        print(f"  {virtual_path} -> {external_path}")
    print(f"Updated      : {to_posix_abs(clangd_path)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
