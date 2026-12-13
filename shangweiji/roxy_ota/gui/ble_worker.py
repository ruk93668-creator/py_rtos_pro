"""Bleak based BLE discovery worker used only by the GUI debug stage.

This module deliberately does not know the OTA protocol.  It only scans,
connects and reads the GATT table so that the possible UART characteristics
can be inspected manually.
"""

from __future__ import annotations

import asyncio
from typing import Any, Optional

from PySide6.QtCore import QObject, Signal, Slot

try:
    from bleak import BleakClient, BleakScanner
except ImportError:  # pragma: no cover - exercised on machines without bleak
    BleakClient = None  # type: ignore[assignment,misc]
    BleakScanner = None  # type: ignore[assignment,misc]


def normalize_property(value: Any) -> str:
    """Return a stable human-readable GATT property name."""

    # 统一字符串和枚举形式的属性名，便于比较不同后端的扫描结果。
    name = str(value).strip().lower()
    if "." in name:
        name = name.rsplit(".", 1)[-1]
    return name.replace("_", "-")


def analyze_gatt_services(services: Any) -> dict[str, Any]:
    """Convert Bleak services into log-friendly data and find unique hints.

    A characteristic is considered writable when it has either ``write`` or
    ``write-without-response``.  The result is only a diagnostic hint; this
    function never assigns a protocol UUID or claims CF6208 compatibility.
    """

    # 按服务保留特征列表，同时收集所有特征以便跨服务统计。
    service_items: list[dict[str, Any]] = []
    characteristics: list[dict[str, Any]] = []
    for service in services:
        service_item = {"uuid": str(service.uuid), "characteristics": []}
        for characteristic in service.characteristics:
            properties = [normalize_property(item) for item in characteristic.properties]
            item = {
                "uuid": str(characteristic.uuid),
                "properties": properties,
            }
            service_item["characteristics"].append(item)
            characteristics.append(item)
        service_items.append(service_item)

    # 只在候选唯一时返回 UUID，供界面提示。
    writable = [
        item
        for item in characteristics
        if {"write", "write-without-response"}.intersection(item["properties"])
    ]
    notify = [item for item in characteristics if "notify" in item["properties"]]
    return {
        "services": service_items,
        "write_uuid": writable[0]["uuid"] if len(writable) == 1 else None,
        "notify_uuid": notify[0]["uuid"] if len(notify) == 1 else None,
    }


class BleSessionWorker(QObject):
    """Own one asyncio loop and one optional BleakClient in a QThread."""

    ready = Signal()
    scan_finished = Signal(object)
    connected = Signal(object)
    disconnected = Signal(str)
    gatt_finished = Signal(object)
    error = Signal(str)

    def __init__(self, scan_timeout: float = 5.0) -> None:
        super().__init__()
        self.scan_timeout = scan_timeout
        # 后台线程拥有独立事件循环，所有 Bleak 会话都在同一循环内执行。
        self._loop = asyncio.new_event_loop()
        self._client: Any = None
        self._devices: dict[str, Any] = {}
        self._connected_address: Optional[str] = None
        self._disconnect_requested = False
        self._closed = False

    @staticmethod
    def is_available() -> bool:
        # 扫描与连接组件必须同时存在，界面才启用 BLE 调试。
        return BleakScanner is not None and BleakClient is not None

    @Slot()
    def run(self) -> None:
        """Run the BLE asyncio loop until the GUI closes."""

        # 把事件循环绑定到工作线程，准备好后再通知界面。
        asyncio.set_event_loop(self._loop)
        self.ready.emit()
        try:
            self._loop.run_forever()
        finally:
            # 线程结束时关闭事件循环，后续请求由提交入口拒绝。
            self._closed = True
            if not self._loop.is_closed():
                self._loop.close()

    def _submit(self, coroutine: Any) -> None:
        # 工作线程已关闭时立即向界面反馈，保持调用方异步。
        if self._closed or self._loop.is_closed():
            self.error.emit("BLE 调试线程已关闭")
            return
        try:
            # 从调用方线程安全地投递协程，由 BLE 线程执行。
            future = asyncio.run_coroutine_threadsafe(coroutine, self._loop)
        except RuntimeError as exc:
            self.error.emit(f"BLE 操作无法启动：{exc}")
            return

        def report_exception(done: Any) -> None:
            # 将任务中的异常反馈给主线程，已取消的任务无需弹出错误。
            try:
                done.result()
            except asyncio.CancelledError:
                pass
            except Exception as exc:  # pragma: no cover - defensive boundary
                self.error.emit(str(exc))

        future.add_done_callback(report_exception)

    def request_scan(self) -> None:
        # 把扫描交给 BLE 事件循环，主界面不阻塞等待。
        self._submit(self._scan_async())

    def request_connect(self, address: str) -> None:
        # 传递用户选定的设备地址，由 BLE 线程建立连接。
        self._submit(self._connect_async(address))

    def request_disconnect(self) -> None:
        # 让拥有连接的工作线程执行主动断开。
        self._submit(self._disconnect_async())

    def request_discover_gatt(self) -> None:
        # 在当前连接的事件循环中读取服务表。
        self._submit(self._discover_gatt_async())

    def shutdown(self) -> None:
        """Disconnect and stop the worker loop during application shutdown."""

        # 事件循环可能随窗口关闭而提前退出，避免重复提交关闭任务。
        if self._closed or self._loop.is_closed():
            return
        self._submit(self._shutdown_async())

    async def _scan_async(self) -> None:
        if not self.is_available():
            self.error.emit("未安装 bleak，无法扫描 BLE")
            return
        try:
            # 缓存按地址索引的设备对象，后续连接可复用本次扫描结果。
            devices = await BleakScanner.discover(timeout=self.scan_timeout)
            self._devices = {
                str(device.address): device
                for device in devices
                if getattr(device, "address", None)
            }
            # 只把名称和地址交给界面，Bleak 设备对象留在工作线程。
            result = [
                {
                    "name": str(getattr(device, "name", None) or "未命名设备"),
                    "address": str(device.address),
                }
                for device in devices
                if getattr(device, "address", None)
            ]
            result.sort(key=lambda item: (item["name"].lower(), item["address"].lower()))
            self.scan_finished.emit(result)
        except Exception as exc:
            self.error.emit(f"BLE 扫描失败：{exc}")

    async def _connect_async(self, address: str) -> None:
        if not self.is_available():
            self.error.emit("未安装 bleak，无法连接 BLE")
            return
        try:
            # 如有旧连接，先断开，再从扫描缓存或按地址查找到目标设备。
            if self._client is not None and getattr(self._client, "is_connected", False):
                await self._client.disconnect()
            device = self._devices.get(address)
            if device is None:
                device = await BleakScanner.find_device_by_address(address, timeout=10.0)
            if device is None:
                raise RuntimeError(f"未找到 BLE 设备：{address}")
            self._client = BleakClient(device, disconnected_callback=self._on_disconnected)
            # 连接得到确认后才发布设备信息。
            await self._client.connect()
            if not getattr(self._client, "is_connected", False):
                raise RuntimeError("BLE 连接未建立")
            self._connected_address = address
            self.connected.emit(
                {
                    "name": str(getattr(device, "name", None) or "未命名设备"),
                    "address": address,
                }
            )
        except Exception as exc:
            # 连接失败时清除未建立的会话，避免界面继续使用旧地址。
            self._client = None
            self._connected_address = None
            self.error.emit(f"BLE 连接失败：{exc}")

    async def _disconnect_async(self) -> None:
        # 标记主动断开，使底层回调和本路径不会重复通知界面。
        address = self._connected_address or ""
        self._disconnect_requested = True
        try:
            if self._client is not None and getattr(self._client, "is_connected", False):
                await self._client.disconnect()
        except Exception as exc:
            self.error.emit(f"BLE 断开失败：{exc}")
        finally:
            # 即使驱动报告断开错误，也结束本地会话并恢复界面状态。
            self._disconnect_requested = False
            self._client = None
            self._connected_address = None
            self.disconnected.emit(address)

    async def _discover_gatt_async(self) -> None:
        # 只有已连接的客户端才能提供 GATT 服务表。
        if self._client is None or not getattr(self._client, "is_connected", False):
            self.error.emit("BLE 设备尚未连接")
            return
        try:
            result = analyze_gatt_services(self._client.services)
            self.gatt_finished.emit(result)
        except Exception as exc:
            self.error.emit(f"GATT 枚举失败：{exc}")

    def _on_disconnected(self, _client: Any) -> None:
        # 主动断开由请求路径通知，这里处理设备意外掉线。
        if self._disconnect_requested:
            return
        address = self._connected_address or ""
        self._client = None
        self._connected_address = None
        self.disconnected.emit(address)

    async def _shutdown_async(self) -> None:
        # 先尽力断开客户端，无论驱动是否成功都要停止工作循环。
        try:
            if self._client is not None and getattr(self._client, "is_connected", False):
                await self._client.disconnect()
        except Exception:
            pass
        self._client = None
        self._connected_address = None
        self._loop.stop()


__all__ = ["BleSessionWorker", "analyze_gatt_services", "normalize_property"]
