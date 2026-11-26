# SPDX-License-Identifier: MIT
"""GhidraMCP's headless server, sharing the project between sessions (run by tools/ghidra/mcp.ps1).

GhidraMCP 2.0's own headless mode starts Ghidra and opens the project when its MCP client starts and keeps it until the
client exits. A Ghidra project opens in one process only, so the first Claude session that started held it for days while
every later session's server failed once at its start ("Project 'LE1' ... is locked") and never tried again (2026-11-26:
seven servers, the lock held since 11/23 by a session nobody used).

This runs the same server (GhidraMCP's own MCP tools and its HeadlessBackend, imported, not copied) with three changes:
  - the project opens at the first tool call, not when the session starts (Ghidra's JVM still starts at once, before the
    MCP thread, as GhidraMCP starts it: started later from the loop it hung at "Starting Ghidra");
  - the project is saved and closed after --idle-minutes without a call (default 10), and opened again by the next call;
  - a call that finds the project locked by another process says so and the next call tries again.

Ghidra's project APIs must run on the thread that started the JVM (GhidraMCP's HeadlessSession says so), so the main thread
does every open and close; the MCP server's thread only asks for them. Written against ghidra-mcp 2.0.0 (its server reports
1.30.0); it reads HeadlessSession's private fields, and stops with a clear error if they're gone.
"""

from __future__ import annotations

import logging
import os
import sys
import threading
import time
from typing import Any

from ghidra_mcp.backend import BackendError, DeferredBackend, GhidraBackend
from ghidra_mcp.cli import build_parser, serve
from ghidra_mcp.headless import HeadlessError, HeadlessOptions, HeadlessSession, protect_stdout
from ghidra_mcp.server import create_server

logger = logging.getLogger("ghidra_mcp.shared")


class OnDemandBackend(DeferredBackend):
    """The MCP tools' backend: a call while the program is closed asks the main thread to open it and waits."""

    def __init__(self, connect_timeout: float, read_timeout: float, wait_timeout: float):
        super().__init__(connect_timeout, read_timeout, wait_timeout)
        self.status = "closed"
        self.wanted = threading.Event()
        self.guard = threading.Lock()
        self.in_flight = 0
        self.last_call = time.monotonic()

    def mark_closed(self, status: str = "closed") -> None:
        self.status = status
        self._failure = None
        self._ready.clear()

    def request(self, method: str, endpoint: str, params: dict[str, Any] | None = None) -> Any:
        with self.guard:
            self.in_flight += 1
            self.last_call = time.monotonic()
            if self.status != "ready" and self.status not in ("opening", "opening project", "importing", "analyzing"):
                self.mark_closed("opening")
                self.wanted.set()
        try:
            if not self._ready.wait(self.wait_timeout):
                raise BackendError("NOT_READY", f"The program is still being opened ({self.status}). Retry shortly.")
            if self._failure is not None:
                raise BackendError("HEADLESS_FAILED", f"{self._failure} (the next call tries again)")
            return GhidraBackend.request(self, method, endpoint, params)
        finally:
            with self.guard:
                self.in_flight -= 1
                self.last_call = time.monotonic()


def release(session: HeadlessSession) -> None:
    """HeadlessSession.close() without ending the session: save the program, stop its backend, close the project."""
    try:
        if session._server is not None:
            session._server.stop()
        if session._program is not None:
            if session._should_save() and session._program.isChanged():
                logger.info("Saving %s", session._program.getName())
                session._program.save("ghidra-mcp shared session", session._task_monitor())
            session._program.release(session._consumer)
        if session._project is not None:
            session._project.close()
    finally:
        session._server = None
        session._program = None
        session._consumer = None
        session._project = None


def main() -> None:
    parser = build_parser()
    parser.add_argument("--idle-minutes", type=float, default=10.0,
                        help="close the project after this long without a call (default 10; 0: never)")
    args = parser.parse_args()
    if not args.headless or args.binary is None:
        parser.error("this server is headless only: --headless --binary <exe> --project <dir> --project-name <name>")
    logging.basicConfig(level=logging.INFO, stream=sys.stderr, format="%(levelname)s:%(name)s:%(message)s")
    if args.transport == "stdio":
        protect_stdout()

    options = HeadlessOptions(
        binary=args.binary.expanduser().resolve(),
        project_dir=args.project,
        project_name=args.project_name,
        analyze=not args.no_analyze,
        save=args.save,
        ghidra_install_dir=args.ghidra_install_dir,
        extension_jar=args.extension_jar,
        language=args.language,
        compiler=args.compiler,
    )
    backend = OnDemandBackend(args.connect_timeout, args.timeout, args.ready_timeout)
    session = HeadlessSession(options, backend)
    for field in ("_server", "_program", "_consumer", "_project", "_closing"):
        if not hasattr(session, field):
            logger.error("ghidra-mcp's HeadlessSession has no %s: this wrapper needs updating for its version", field)
            sys.exit(1)
    try:
        session.start()  # the JVM only (no project): on the main thread, before the MCP thread, as GhidraMCP does
    except HeadlessError as e:
        logger.error("%s", e)
        sys.exit(1)

    mcp = create_server(backend, args.mcp_host, args.mcp_port, capabilities=set())
    stopping = threading.Event()

    def serve_then_stop() -> None:
        try:
            serve(mcp, args)
        except Exception:
            logger.exception("MCP server failed")
        finally:
            stopping.set()

    threading.Thread(target=serve_then_stop, name="ghidra-mcp-server", daemon=True).start()
    idle_s = max(args.idle_minutes, 0.0) * 60.0
    open_ = False
    exit_code = 0
    logger.info("Waiting for the first call (no project open; closed again after %s)",
                f"{args.idle_minutes:g} idle minutes" if idle_s > 0 else "never")
    try:
        while not stopping.wait(0.5):
            if backend.wanted.is_set():
                backend.wanted.clear()
                if not open_:
                    try:
                        session.load()  # opens the project and the program, serves it: backend.set_ready(url)
                        open_ = True
                        logger.info("Opened the project for a call")
                    except Exception as e:  # noqa: BLE001 - reported to the call, tried again on the next
                        try:
                            release(session)
                        except Exception:  # noqa: BLE001
                            logger.exception("Cleaning up after a failed open")
                        message = f"{e.__class__.__name__}: {e}"
                        if isinstance(e, HeadlessError) and "locked" in str(e):
                            message += " (another Claude session's Ghidra server or decompile.ps1 has it; theirs closes it after its idle minutes)"
                        logger.warning("%s", message)
                        backend.set_failed(message)
            if open_ and idle_s > 0:
                with backend.guard:
                    idle = backend.in_flight == 0 and time.monotonic() - backend.last_call > idle_s
                    if idle:
                        backend.mark_closed("closing")
                if idle:
                    release(session)
                    open_ = False
                    with backend.guard:
                        if backend.status == "closing":
                            backend.mark_closed("closed")
                    logger.info("Closed the project after %g idle minutes (the next call opens it again)", args.idle_minutes)
    except KeyboardInterrupt:
        pass
    finally:
        try:
            if open_:
                release(session)
        except Exception:  # noqa: BLE001
            logger.exception("Error while closing the Ghidra session")
            exit_code = 1
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.flush()
        except (OSError, ValueError):
            pass
    os._exit(exit_code)


if __name__ == "__main__":
    main()
