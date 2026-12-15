#!/usr/bin/env python3
"""Trigger Unreal Engine shader / material recompilation via Python Remote Execution."""

from __future__ import annotations

import argparse
import json
import os
import socket
import sys
import time
from pathlib import Path

try:
    import winreg
except ImportError:  # pragma: no cover - Windows-only helper
    winreg = None  # type: ignore[assignment]

UE_BUILDS_REG_PATH = r"Software\Epic Games\Unreal Engine\Builds"
DISCOVERY_TIMEOUT_SECONDS = 3.0
POLL_INTERVAL_SECONDS = 0.1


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


def get_free_tcp_port(bind_addr: str = "127.0.0.1") -> int:
    """Allocate an ephemeral free local TCP port."""
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        sock.bind((bind_addr, 0))
        return int(sock.getsockname()[1])


def pick_target_node(nodes: list[dict], project_stem: str) -> dict | None:
    """Prefer the UE node matching project_stem; otherwise return the first node."""
    if not nodes:
        return None
    for node in nodes:
        if node.get("project_name") == project_stem:
            return node
    return nodes[0]


def format_node(node: dict) -> str:
    """Format discovered UE node metadata for readable logging."""
    return (
        f"node_id={node.get('node_id')} "
        f"project={node.get('project_name')!r} "
        f"engine={node.get('engine_version')!r} "
        f"machine={node.get('machine')!r}"
    )


def build_remote_script(material_path: str | None) -> str:
    """Build the Python snippet executed inside Unreal Editor."""
    if material_path:
        mat_literal = json.dumps(material_path)
        return (
            "import unreal\n"
            f"asset_path = {mat_literal}\n"
            "asset = unreal.load_asset(asset_path)\n"
            "if asset is None:\n"
            "    raise RuntimeError(f'Material asset not found: {asset_path}')\n"
            "unreal.MaterialEditingLibrary.recompile_material(asset)\n"
            "print(f'Recompiled material: {asset_path}')\n"
        )

    return (
        "import unreal\n"
        "world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()\n"
        'unreal.SystemLibrary.execute_console_command(world, "recompileshaders changed")\n'
        "print('Executed console command: recompileshaders changed')\n"
    )


def main() -> int:
    default_project = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(
        description="Reload changed shaders or recompile a material in a running Unreal Editor."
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
    parser.add_argument(
        "--ping-only",
        action="store_true",
        help="Only discover running UE Python remote execution nodes and print their info.",
    )
    parser.add_argument(
        "--material",
        default=None,
        help="Optional UE asset path (e.g. /Game/Materials/M_Test) to recompile instead of recompileshaders changed.",
    )
    args = parser.parse_args()

    project_root = Path(args.project).resolve()
    uproject_path = find_uproject(project_root)
    project_stem = uproject_path.stem if uproject_path else project_root.name

    engine_root = resolve_engine_root(project_root, args.engine)
    python_plugin_dir = (
        engine_root
        / "Engine"
        / "Plugins"
        / "Experimental"
        / "PythonScriptPlugin"
        / "Content"
        / "Python"
    )
    if not (python_plugin_dir / "remote_execution.py").is_file():
        print(
            f"[error] Official remote_execution.py not found under: {python_plugin_dir}",
            file=sys.stderr,
        )
        return 1

    sys.path.insert(0, str(python_plugin_dir))
    import remote_execution  # type: ignore[import-not-found]

    free_port = get_free_tcp_port("127.0.0.1")
    config = remote_execution.RemoteExecutionConfig()
    config.multicast_group_endpoint = ("239.0.0.1", 6766)
    config.multicast_bind_address = "127.0.0.1"
    config.multicast_ttl = 0
    config.command_endpoint = ("127.0.0.1", free_port)

    remote_exec = remote_execution.RemoteExecution(config)
    remote_exec.start()
    try:
        deadline = time.monotonic() + DISCOVERY_TIMEOUT_SECONDS
        target_node: dict | None = None
        nodes: list[dict] = []

        while time.monotonic() < deadline:
            nodes = remote_exec.remote_nodes
            exact = [n for n in nodes if n.get("project_name") == project_stem]
            if exact:
                target_node = exact[0]
                break
            time.sleep(POLL_INTERVAL_SECONDS)

        if target_node is None:
            nodes = remote_exec.remote_nodes
            target_node = pick_target_node(nodes, project_stem)

        if target_node is None:
            print(
                f"[error] No running Unreal Editor Python Remote Execution node found for project "
                f"'{project_stem}' within {DISCOVERY_TIMEOUT_SECONDS:.1f}s.\n"
                "Please ensure Unreal Editor is open and PythonScriptPlugin Remote Execution is enabled "
                "(Project Settings -> Plugins -> Python -> Enable Remote Execution, "
                "Multicast 239.0.0.1:6766, Bind 127.0.0.1).",
                file=sys.stderr,
            )
            return 1

        if target_node.get("project_name") != project_stem:
            print(
                f"[warn] No node matched project_name={project_stem!r}; "
                f"using available node: {format_node(target_node)}",
                file=sys.stderr,
            )

        if args.ping_only:
            print(f"Discovered {len(nodes)} UE node(s); selected: {format_node(target_node)}")
            for idx, node in enumerate(nodes, start=1):
                print(f"  [{idx}] {json.dumps(node, ensure_ascii=False)}")
            return 0

        print(f"Connecting to UE node: {format_node(target_node)}")
        remote_exec.open_command_connection(target_node["node_id"])
        script = build_remote_script(args.material)
        response = remote_exec.run_command(
            script,
            unattended=True,
            exec_mode=remote_execution.MODE_EXEC_FILE,
            raise_on_failure=False,
        )

        for entry in response.get("output") or []:
            text = str(entry.get("output", "")).rstrip()
            if text:
                print(text)

        if not response.get("success"):
            print(
                f"[error] Remote command failed: {response.get('result')}",
                file=sys.stderr,
            )
            return 1

        return 0
    finally:
        remote_exec.stop()


if __name__ == "__main__":
    raise SystemExit(main())
