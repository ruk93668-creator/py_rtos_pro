"""Resolve files relative to the application, independently of the CWD."""

from __future__ import annotations

import sys
from pathlib import Path


def get_app_dir() -> Path:
    """Return the directory containing the script or frozen executable."""

    # 外部文件随可执行程序部署，打包时应以程序目录为基准。
    if getattr(sys, "frozen", False):
        return Path(sys.executable).resolve().parent
    # 源码模式使用 GUI 启动脚本所在目录。
    return Path(__file__).resolve().parents[2]


def resource_path(relative_path: str | Path) -> Path:
    """Return a bundled resource path in source and PyInstaller modes."""

    # 内置图片等资源在打包版中位于 PyInstaller 解包目录。
    bundle_root = getattr(sys, "_MEIPASS", None)
    base = Path(bundle_root) if bundle_root else get_app_dir()
    return base / Path(relative_path)


def external_package_path(filename: str = "info.ciallo") -> Path:
    """Return the package location beside the script or executable."""

    # 可替换的固件包与程序并列部署，使用外部路径。
    return get_app_dir() / filename


def find_external_package(filename: str = "info.ciallo") -> Path | None:
    """Find a regular external package without touching or copying it."""

    # 只有实际存在的普通文件才参与启动时自动加载。
    candidate = external_package_path(filename)
    return candidate if candidate.is_file() else None
