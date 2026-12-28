#!/usr/bin/env python3
"""
Multi-instance end-to-end Multiplayer Test Suite for Dawn of Antiquity.

Spawns multiple real `./build/empires` game instances (hidden & muted via
AOE_PLAYTEST_DIR and SDL_AUDIO_DRIVER=dummy — never stealing focus), drives
them through real networking, lobby setup, chat, gameplay orders, entity/resource
synchronization, and authoritative match-end states across:

  1. tcp_1v1              - Direct TCP/IP 1v1 full match lifecycle (2 instances)
  2. coop_shared_slot     - 2-player Co-op on Slot 1 vs Human + AI + Closed (3 instances)
  3. coop_disconnect      - Mid-game Co-op partner disconnect resilience (3 instances)
  4. online_webrtc_p2p    - Decentralized Room Code (WebRTC P2P) + Co-op (2 instances)
  5. lobby_sync_controls  - Host lobby controls, ready-reset, slot locks (2 instances)
"""

from __future__ import annotations

import argparse
import atexit
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Dict, List, Optional, Tuple


ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
BINARY = BUILD / "empires"
RUN_ROOT = BUILD / "mp-suite"

ACTIVE_INSTANCES: List["GameInstance"] = []

MENU_START = 1
MENU_MP_HOST = 6
MENU_MP_GAME = 8

CHAT_ALL = 0
CHAT_ALLIES = 1
CHAT_COOP = 2
CHAT_SYSTEM = 3

PTYPE_HUMAN = 0
PTYPE_CPU = 1


class SkipScenario(Exception):
    pass


def _cleanup_all() -> None:
    for inst in list(ACTIVE_INSTANCES):
        try:
            inst.stop(force_fast=True)
        except Exception:
            pass


atexit.register(_cleanup_all)


def _handle_sig(signum: int, _frame: object) -> None:
    _cleanup_all()
    sys.exit(128 + signum)


signal.signal(signal.SIGINT, _handle_sig)
signal.signal(signal.SIGTERM, _handle_sig)


@dataclass
class UnitSnapshot:
    ref: str
    player: int
    etype: int
    alive: int
    state: int
    x: float
    y: float
    train: int
    hp: int


@dataclass
class ChatLine:
    channel: int
    player_color: int
    sender: str
    text: str


class GameInstance:
    """Manages one real hidden/muted `./build/empires` process via AOE_PLAYTEST_DIR."""

    def __init__(self, name: str, work_dir: Path) -> None:
        self.name = name
        self.dir = work_dir / name
        self.dir.mkdir(parents=True, exist_ok=True)
        self.log_path = self.dir / "empires.log"
        self._log_file = open(self.log_path, "wb")
        self.proc: Optional[subprocess.Popen[bytes]] = None
        self._stopped = False

    def start(self, ready_timeout: float = 25.0, asset_timeout: float = 35.0) -> None:
        env = os.environ.copy()
        env["AOE_PLAYTEST_DIR"] = str(self.dir)
        env["SDL_AUDIO_DRIVER"] = "dummy"
        env.pop("SDL_SOUNDFONTS", None)

        self.proc = subprocess.Popen(
            [str(BINARY)],
            cwd=str(BUILD),
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=self._log_file,
            stderr=subprocess.STDOUT,
        )
        ACTIVE_INSTANCES.append(self)

        # Wait for playtest harness ready marker
        ready_file = self.dir / "ready"
        deadline = time.monotonic() + ready_timeout
        while time.monotonic() < deadline:
            if self.proc.poll() is not None:
                raise RuntimeError(
                    f"[{self.name}] exited early with code {self.proc.returncode} "
                    f"before ready.\n{self.log_tail()}"
                )
            if ready_file.exists():
                break
            time.sleep(0.05)
        else:
            raise TimeoutError(
                f"[{self.name}] timed out waiting for playtest ready.\n{self.log_tail()}"
            )

        # Wait until assets finish loading and main menu (menu=1) is reached
        self.wait_for(
            lambda st: st.get("assets") == 1 and st.get("menu") == MENU_START,
            "assets loaded and start menu active",
            timeout=asset_timeout,
        )
        # Disable UPnP in automated tests so we never touch the host's real router
        self.cmd("mp upnp 0")

    def is_running(self) -> bool:
        return self.proc is not None and self.proc.poll() is None

    def log_tail(self, max_lines: int = 30) -> str:
        try:
            self._log_file.flush()
            text = self.log_path.read_text(encoding="utf-8", errors="replace")
            lines = text.splitlines()[-max_lines:]
            return f"--- {self.name} log tail ({self.log_path}) ---\n" + "\n".join(lines)
        except Exception as exc:
            return f"(could not read log: {exc})"

    def cmd(self, command: str, timeout: float = 15.0, check_ok: bool = True) -> str:
        if not self.is_running():
            raise RuntimeError(
                f"[{self.name}] cannot send `{command}`: process already exited "
                f"(rc={self.proc.returncode if self.proc else None}).\n{self.log_tail()}"
            )

        ack_path = self.dir / "ack"
        cmd_tmp = self.dir / "cmd.tmp"
        cmd_path = self.dir / "cmd"
        if ack_path.exists():
            ack_path.unlink()

        cmd_tmp.write_text(command + "\n", encoding="utf-8")
        os.replace(cmd_tmp, cmd_path)

        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if ack_path.exists():
                resp = ack_path.read_text(encoding="utf-8", errors="replace").strip()
                try:
                    ack_path.unlink()
                except FileNotFoundError:
                    pass
                if check_ok and not resp.startswith("ok"):
                    raise AssertionError(
                        f"[{self.name}] command `{command}` returned `{resp}`"
                    )
                return resp
            if self.proc is not None and self.proc.poll() is not None:
                # For `quit`, exiting before or right around ack is fine
                if command.strip() == "quit":
                    return "ok quit"
                raise RuntimeError(
                    f"[{self.name}] exited (rc={self.proc.returncode}) while waiting "
                    f"for ack to `{command}`.\n{self.log_tail()}"
                )
            time.sleep(0.025)

        raise TimeoutError(
            f"[{self.name}] timed out ({timeout}s) waiting for ack to `{command}`.\n"
            f"{self.log_tail()}"
        )

    def info(self) -> Dict[str, object]:
        raw = self.cmd("mp info")
        out: Dict[str, object] = {}
        str_keys = {"alive_mask", "room", "transport"}
        for tok in raw.split()[2:]:
            if "=" not in tok:
                continue
            k, v = tok.split("=", 1)
            if k in str_keys:
                out[k] = v
            else:
                try:
                    out[k] = int(v)
                except ValueError:
                    out[k] = v
        return out

    def wait_for(
        self,
        predicate: Callable[[Dict[str, object]], bool],
        description: str,
        timeout: float = 20.0,
        interval: float = 0.12,
    ) -> Dict[str, object]:
        deadline = time.monotonic() + timeout
        last: Dict[str, object] = {}
        while time.monotonic() < deadline:
            last = self.info()
            if predicate(last):
                return last
            time.sleep(interval)
        raise AssertionError(
            f"[{self.name}] timed out ({timeout}s) waiting for {description}; "
            f"last info={last}\n{self.log_tail()}"
        )

    def chatlog(self) -> List[ChatLine]:
        path = self.dir / "chatlog.txt"
        self.cmd(f"mp chatlog {path}")
        if not path.exists():
            return []
        entries: List[ChatLine] = []
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            parts = line.split("|", 3)
            if len(parts) == 4:
                entries.append(
                    ChatLine(
                        channel=int(parts[0]),
                        player_color=int(parts[1]),
                        sender=parts[2],
                        text=parts[3],
                    )
                )
        return entries

    def wait_chat(
        self,
        predicate: Callable[[ChatLine], bool],
        description: str,
        timeout: float = 10.0,
    ) -> ChatLine:
        deadline = time.monotonic() + timeout
        last_log: List[ChatLine] = []
        while time.monotonic() < deadline:
            last_log = self.chatlog()
            for entry in last_log:
                if predicate(entry):
                    return entry
            time.sleep(0.12)
        raise AssertionError(
            f"[{self.name}] timed out waiting for chat ({description}); "
            f"entries={last_log}"
        )

    def units(self) -> Dict[str, UnitSnapshot]:
        path = self.dir / "units.txt"
        self.cmd(f"mp units {path}")
        result: Dict[str, UnitSnapshot] = {}
        if not path.exists():
            return result
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            parts = line.split()
            if not parts:
                continue
            ref = parts[0]
            kv = dict(p.split("=", 1) for p in parts[1:] if "=" in p)
            result[ref] = UnitSnapshot(
                ref=ref,
                player=int(kv["p"]),
                etype=int(kv["t"]),
                alive=int(kv["alive"]),
                state=int(kv["state"]),
                x=float(kv["x"]),
                y=float(kv["y"]),
                train=int(kv["train"]),
                hp=int(kv["hp"]),
            )
        return result

    def stop(self, force_fast: bool = False) -> None:
        if self._stopped:
            return
        self._stopped = True
        try:
            if self.proc is not None and self.proc.poll() is None:
                if not force_fast:
                    try:
                        self.cmd("quit", timeout=3.0, check_ok=False)
                        self.proc.wait(timeout=4.0)
                    except Exception:
                        pass
                if self.proc.poll() is None:
                    self.proc.terminate()
                    try:
                        self.proc.wait(timeout=2.0)
                    except subprocess.TimeoutExpired:
                        self.proc.kill()
                        self.proc.wait(timeout=2.0)
        finally:
            try:
                self._log_file.close()
            except Exception:
                pass
            if self in ACTIVE_INSTANCES:
                ACTIVE_INSTANCES.remove(self)


def spawn_instances(names: List[str], work_dir: Path) -> List[GameInstance]:
    """Launch instances concurrently so startup asset loading runs in parallel."""
    instances = [GameInstance(n, work_dir) for n in names]
    # Start all OS processes first
    for inst in instances:
        env = os.environ.copy()
        env["AOE_PLAYTEST_DIR"] = str(inst.dir)
        env["SDL_AUDIO_DRIVER"] = "dummy"
        env.pop("SDL_SOUNDFONTS", None)
        inst.proc = subprocess.Popen(
            [str(BINARY)],
            cwd=str(BUILD),
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=inst._log_file,
            stderr=subprocess.STDOUT,
        )
        ACTIVE_INSTANCES.append(inst)

    # Wait for ready + assets on each
    for inst in instances:
        ready_file = inst.dir / "ready"
        deadline = time.monotonic() + 30.0
        while time.monotonic() < deadline:
            if inst.proc is not None and inst.proc.poll() is not None:
                raise RuntimeError(
                    f"[{inst.name}] exited early rc={inst.proc.returncode}\n{inst.log_tail()}"
                )
            if ready_file.exists():
                break
            time.sleep(0.05)
        else:
            raise TimeoutError(f"[{inst.name}] ready timeout\n{inst.log_tail()}")

        inst.wait_for(
            lambda st: st.get("assets") == 1 and st.get("menu") == MENU_START,
            "assets loaded and start menu active",
            timeout=45.0,
        )
        inst.cmd("mp upnp 0")
    return instances


def parse_move_ack(ack: str) -> Tuple[str, float, float, float, float]:
    m = re.search(
        r"ref=(\S+)\s+from=([-0-9.]+),([-0-9.]+)\s+to=([-0-9.]+),([-0-9.]+)", ack
    )
    if not m:
        raise AssertionError(f"unexpected move ack: {ack}")
    return (
        m.group(1),
        float(m.group(2)),
        float(m.group(3)),
        float(m.group(4)),
        float(m.group(5)),
    )


def wait_unit_moved(
    inst: GameInstance,
    ref: str,
    start_x: float,
    start_y: float,
    min_dist: float = 0.25,
    timeout: float = 10.0,
) -> UnitSnapshot:
    deadline = time.monotonic() + timeout
    last_u: Optional[UnitSnapshot] = None
    while time.monotonic() < deadline:
        snap = inst.units()
        u = snap.get(ref)
        if u is not None:
            last_u = u
            dist = ((u.x - start_x) ** 2 + (u.y - start_y) ** 2) ** 0.5
            if dist >= min_dist:
                return u
        time.sleep(0.15)
    raise AssertionError(
        f"[{inst.name}] unit {ref} did not move >= {min_dist} tiles from "
        f"({start_x:.2f},{start_y:.2f}); last={last_u}"
    )


def assert_unit_sync(
    a: GameInstance,
    b: GameInstance,
    ref: str,
    max_delta: float = 2.0,
) -> None:
    ua = a.units().get(ref)
    ub = b.units().get(ref)
    assert ua is not None and ub is not None, f"unit {ref} missing: a={ua} b={ub}"
    assert ua.player == ub.player and ua.etype == ub.etype and ua.alive == ub.alive, (
        f"unit {ref} metadata mismatch: {a.name}={ua} vs {b.name}={ub}"
    )
    dist = ((ua.x - ub.x) ** 2 + (ua.y - ub.y) ** 2) ** 0.5
    assert dist <= max_delta, (
        f"unit {ref} position diverged ({dist:.2f} > {max_delta}): "
        f"{a.name}=({ua.x:.2f},{ua.y:.2f}) vs {b.name}=({ub.x:.2f},{ub.y:.2f})"
    )


# ---------------------------------------------------------------------------
# Scenario 1: Direct TCP/IP 1v1 Full Match Lifecycle (2 real instances)
# ---------------------------------------------------------------------------
def scenario_tcp_1v1(work_dir: Path) -> None:
    port = 34610
    alice, bob = spawn_instances(["alice", "bob"], work_dir)
    try:
        alice.cmd("mp name Alice")
        bob.cmd("mp name Bob")

        alice.cmd(f"mp host {port}")
        alice.wait_for(
            lambda s: s["hosting"] == 1 and s["connected"] == 1 and s["slot"] == 1,
            "Alice hosting on slot 1",
        )
        # Configure compact 2-slot 1v1 lobby BEFORE Bob joins (tests late-join sync!)
        alice.cmd("mp slots 2")
        alice.cmd("mp size 72")
        alice.cmd("mp age 2")
        alice.cmd("mp team 1 1")
        alice.cmd("mp team 2 2")
        alice.wait_for(
            lambda s: s["slots"] == 2 and s["width"] == 72 and s["age"] == 2,
            "Alice lobby configured",
        )

        bob.cmd(f"mp join 127.0.0.1 {port}")
        bob.wait_for(
            lambda s: s["connected"] == 1
            and s["peers"] == 2
            and s["slot"] == 2
            and s["slots"] == 2
            and s["width"] == 72
            and s["age"] == 2,
            "Bob connected with full late-join lobby sync",
        )
        alice.wait_for(lambda s: s["peers"] == 2, "Alice sees 2 peers")

        # Bidirectional lobby chat
        alice.cmd("mp chat all Hello from Alice in lobby")
        bob.cmd("mp chat all Ready for 1v1 Bob here")
        bob.wait_chat(
            lambda c: c.channel == CHAT_ALL and "Hello from Alice in lobby" in c.text,
            "Bob receives Alice lobby chat",
        )
        alice.wait_chat(
            lambda c: c.channel == CHAT_ALL and "Ready for 1v1 Bob here" in c.text,
            "Alice receives Bob lobby chat",
        )

        # Ready up & start match
        alice.cmd("mp ready 1")
        bob.cmd("mp ready 1")
        alice.wait_for(lambda s: s["ready"] == 2, "both players ready")
        alice.cmd("mp start")

        for inst, expected_slot in ((alice, 1), (bob, 2)):
            st = inst.wait_for(
                lambda s, sl=expected_slot: s["menu"] == MENU_MP_GAME
                and s["slot"] == sl
                and s["my_alive"] >= 4
                and s["entities"] > 0,
                f"{inst.name} entered active MP game",
                timeout=25.0,
            )
            assert st["ptype"] == PTYPE_HUMAN, f"{inst.name} should be human: {st}"
            assert st["alive_mask"] == "11", f"unexpected alive_mask: {st}"

        # In-game All chat
        bob.cmd("mp chat all Good luck have fun!")
        alice.wait_chat(
            lambda c: c.channel == CHAT_ALL and "Good luck have fun!" in c.text,
            "Alice receives Bob in-game chat",
        )

        # Both instances issue real actions: train villager + move villager
        alice_food_before = int(alice.info()["food"])
        bob_food_before = int(bob.info()["food"])

        alice.cmd("mp train")
        bob.cmd("mp train")
        alice.wait_for(
            lambda s: s["tc_train"] == 1 and s["food"] == alice_food_before - 50,
            "Alice TC training & food deducted",
        )
        bob.wait_for(
            lambda s: s["tc_train"] == 1 and s["food"] == bob_food_before - 50,
            "Bob TC training & food deducted",
        )

        ref_a, ax0, ay0, _, _ = parse_move_ack(alice.cmd("mp move 4 0"))
        ref_b, bx0, by0, _, _ = parse_move_ack(bob.cmd("mp move -4 0"))

        # Verify both instances observe BOTH moving units!
        wait_unit_moved(alice, ref_a, ax0, ay0)
        wait_unit_moved(bob, ref_a, ax0, ay0)
        wait_unit_moved(bob, ref_b, bx0, by0)
        wait_unit_moved(alice, ref_b, bx0, by0)
        assert_unit_sync(alice, bob, ref_a)
        assert_unit_sync(alice, bob, ref_b)

        # Drive match to authoritative end state: Bob destroys all own entities
        bob.cmd("mp selfdestruct")

        alice_end = alice.wait_for(
            lambda s: s["gameover"] == 1, "Alice gameover", timeout=15.0
        )
        bob_end = bob.wait_for(
            lambda s: s["gameover"] == 1, "Bob gameover", timeout=15.0
        )
        assert alice_end["victory"] == 1, f"Alice should win: {alice_end}"
        assert bob_end["victory"] == 0, f"Bob should lose: {bob_end}"
        assert alice_end["alive_mask"] == "10", f"Alice alive_mask: {alice_end}"
        assert bob_end["alive_mask"] == "10", f"Bob alive_mask: {bob_end}"
    finally:
        bob.stop()
        alice.stop()


# ---------------------------------------------------------------------------
# Scenario 2: Co-op Mode (3 real instances: Alice+Bob Slot 1 vs Carol Slot 2 + AI Slot 3 + Closed Slot 4)
# ---------------------------------------------------------------------------
def scenario_coop_shared_slot(work_dir: Path) -> None:
    port = 34620
    alice, bob, carol = spawn_instances(["alice", "bob", "carol"], work_dir)
    try:
        alice.cmd("mp name Alice")
        bob.cmd("mp name Bob")
        carol.cmd("mp name Carol")

        alice.cmd(f"mp host {port}")
        alice.wait_for(
            lambda s: s["hosting"] == 1 and s["connected"] == 1 and s["slot"] == 1,
            "Alice hosting on slot 1",
        )
        alice.cmd("mp slots 4")
        alice.cmd("mp size 72")
        alice.cmd("mp slot 3 cpu")
        alice.cmd("mp slot 4 closed")
        alice.cmd("mp team 1 1")
        alice.cmd("mp team 2 2")
        alice.cmd("mp team 3 2")  # AI allied with Carol so Team 2 wins when Slot 1 falls

        bob.cmd(f"mp join 127.0.0.1 {port}")
        bob.wait_for(lambda s: s["connected"] == 1 and s["peers"] == 2, "Bob connected")

        # Bob explicitly claims Slot 1 to share civilization with Alice (Co-op!)
        bob.cmd("mp claim 1")
        for inst in (alice, bob):
            inst.wait_for(
                lambda s: s["slot"] == 1 and s["slot1_owners"] == 2,
                f"{inst.name} sees Co-op Slot 1 with 2 owners",
            )

        # Carol joins and claims Slot 2
        carol.cmd(f"mp join 127.0.0.1 {port}")
        carol.wait_for(lambda s: s["connected"] == 1 and s["peers"] == 3, "Carol connected")
        carol.cmd("mp claim 2")
        carol.wait_for(lambda s: s["slot"] == 2 and s["slot1_owners"] == 2, "Carol on Slot 2")
        alice.wait_for(lambda s: s["peers"] == 3 and s["slot1_owners"] == 2, "Alice sees 3 peers")

        # Chat channel isolation test in lobby:
        # 1) Co-op channel from Alice -> Bob MUST get it, Carol MUST NOT
        alice.cmd("mp chat coop Secret coop strategy alpha")
        # 2) Allies channel from Bob -> Alice MUST get it, Carol MUST NOT
        bob.cmd("mp chat allies Secret team one plan beta")
        # 3) All channel from Carol -> all 3 MUST get it (also acts as ordering barrier!)
        carol.cmd("mp chat all Public hello from Carol gamma")

        bob.wait_chat(
            lambda c: c.channel == CHAT_COOP and "Secret coop strategy alpha" in c.text,
            "Bob receives Co-op chat",
        )
        alice.wait_chat(
            lambda c: c.channel == CHAT_ALLIES and "Secret team one plan beta" in c.text,
            "Alice receives Allies chat",
        )
        for inst in (alice, bob, carol):
            inst.wait_chat(
                lambda c: c.channel == CHAT_ALL and "Public hello from Carol gamma" in c.text,
                f"{inst.name} receives Carol public chat",
            )
        carol_texts = [c.text for c in carol.chatlog()]
        assert not any("Secret coop strategy alpha" in t for t in carol_texts), (
            f"Carol leaked Co-op chat! {carol_texts}"
        )
        assert not any("Secret team one plan beta" in t for t in carol_texts), (
            f"Carol leaked Team 1 Allies chat! {carol_texts}"
        )

        # Ready up & start match
        for inst in (alice, bob, carol):
            inst.cmd("mp ready 1")
        alice.wait_for(lambda s: s["ready"] == 3, "all 3 players ready")
        alice.cmd("mp start")

        for inst, expected_slot in ((alice, 1), (bob, 1), (carol, 2)):
            st = inst.wait_for(
                lambda s, sl=expected_slot: s["menu"] == MENU_MP_GAME
                and s["slot"] == sl
                and s["my_alive"] >= 4,
                f"{inst.name} entered active Co-op match",
                timeout=25.0,
            )
            # CRITICAL CO-OP INVARIANT: Slot 1 MUST remain PlayerType::human (0), NEVER CPU!
            assert st["ptype"] == PTYPE_HUMAN, f"AI hijack detected on {inst.name}: {st}"
            # Slots 1 (Co-op), 2 (Carol), 3 (CPU) alive; Slot 4 (Closed) inactive -> 1110
            assert st["alive_mask"] == "1110", f"unexpected alive_mask on {inst.name}: {st}"

        # Shared resource & coordinated Co-op control verification
        a0 = alice.info()
        b0 = bob.info()
        assert a0["food"] == b0["food"] and a0["wood"] == b0["wood"], (
            f"Co-op starting resources diverged: alice={a0} bob={b0}"
        )
        start_food = int(a0["food"])

        # Bob queues a villager at shared Slot 1 TC -> BOTH Alice & Bob see tc_train=1 and food - 50
        bob.cmd("mp train")
        for inst in (alice, bob):
            inst.wait_for(
                lambda s: s["tc_train"] == 1 and s["food"] == start_food - 50,
                f"{inst.name} sees Bob's Co-op villager training + shared food drop",
            )

        # Alice moves a shared Slot 1 villager -> Bob AND Carol observe movement in sync
        ref_v, vx0, vy0, _, _ = parse_move_ack(alice.cmd("mp move 4 2"))
        wait_unit_moved(alice, ref_v, vx0, vy0)
        wait_unit_moved(bob, ref_v, vx0, vy0)
        wait_unit_moved(carol, ref_v, vx0, vy0)
        assert_unit_sync(alice, bob, ref_v)
        assert_unit_sync(alice, carol, ref_v)

        # Alice cancels Bob's queued villager -> BOTH Alice & Bob get the +50 food refund
        alice.cmd("mp canceltrain")
        for inst in (alice, bob):
            inst.wait_for(
                lambda s: s["tc_train"] == 0 and s["food"] == start_food,
                f"{inst.name} sees Alice's Co-op canceltrain + 50 food refund",
            )

        # In-game Co-op chat stays private to Alice & Bob
        bob.cmd("mp chat coop Ingame coop ping delta")
        alice.cmd("mp chat all Ingame public ping epsilon")
        alice.wait_chat(
            lambda c: c.channel == CHAT_COOP and "Ingame coop ping delta" in c.text,
            "Alice receives in-game Co-op chat",
        )
        carol.wait_chat(
            lambda c: c.channel == CHAT_ALL and "Ingame public ping epsilon" in c.text,
            "Carol receives in-game public chat",
        )
        assert not any("Ingame coop ping delta" in c.text for c in carol.chatlog()), (
            "Carol leaked in-game Co-op chat!"
        )

        # Consistent Co-op end state: Bob destroys all shared Slot 1 entities
        bob.cmd("mp selfdestruct")
        a_end = alice.wait_for(lambda s: s["gameover"] == 1, "Alice gameover", timeout=15.0)
        b_end = bob.wait_for(lambda s: s["gameover"] == 1, "Bob gameover", timeout=15.0)
        c_end = carol.wait_for(lambda s: s["gameover"] == 1, "Carol gameover", timeout=15.0)

        assert a_end["victory"] == 0, f"Alice (Co-op Slot 1) should lose: {a_end}"
        assert b_end["victory"] == 0, f"Bob (Co-op Slot 1) should lose: {b_end}"
        assert c_end["victory"] == 1, f"Carol (Team 2) should win: {c_end}"
        assert a_end["alive_mask"] == "0110" and c_end["alive_mask"] == "0110", (
            f"alive_mask mismatch: a={a_end['alive_mask']} c={c_end['alive_mask']}"
        )
    finally:
        carol.stop()
        bob.stop()
        alice.stop()


# ---------------------------------------------------------------------------
# Scenario 3: Co-op Mid-Game Partner Disconnect Resilience (3 real instances)
# ---------------------------------------------------------------------------
def scenario_coop_disconnect(work_dir: Path) -> None:
    port = 34630
    alice, bob, carol = spawn_instances(["alice", "bob", "carol"], work_dir)
    try:
        alice.cmd("mp name Alice")
        bob.cmd("mp name Bob")
        carol.cmd("mp name Carol")

        alice.cmd(f"mp host {port}")
        alice.wait_for(lambda s: s["hosting"] == 1 and s["slot"] == 1, "Alice hosting")
        alice.cmd("mp slots 2")
        alice.cmd("mp size 72")
        alice.cmd("mp team 1 1")
        alice.cmd("mp team 2 2")

        bob.cmd(f"mp join 127.0.0.1 {port}")
        bob.wait_for(lambda s: s["connected"] == 1, "Bob connected")
        bob.cmd("mp claim 1")

        carol.cmd(f"mp join 127.0.0.1 {port}")
        carol.wait_for(lambda s: s["connected"] == 1, "Carol connected")
        carol.cmd("mp claim 2")

        alice.wait_for(
            lambda s: s["peers"] == 3 and s["slot1_owners"] == 2,
            "3 peers with Alice+Bob co-op on Slot 1",
        )
        for inst in (alice, bob, carol):
            inst.cmd("mp ready 1")
        alice.wait_for(lambda s: s["ready"] == 3, "all 3 players ready")
        alice.cmd("mp start")

        for inst in (alice, bob, carol):
            inst.wait_for(
                lambda s: s["menu"] == MENU_MP_GAME and s["my_alive"] >= 4,
                f"{inst.name} in game",
                timeout=25.0,
            )

        # Bob disconnects cleanly mid-game
        bob.stop()

        # Alice MUST stay connected, receive co-op partner disconnect system notice,
        # and retain full control over Slot 1
        alice.wait_for(
            lambda s: s["peers"] == 2 and s["connected"] == 1 and s["slot1_owners"] == 1,
            "Alice sees Bob dropped cleanly",
            timeout=15.0,
        )
        alice.wait_chat(
            lambda c: c.channel == CHAT_SYSTEM
            and "co-op partner remains in control" in c.text,
            "Alice receives co-op partner disconnect system notice",
        )

        food_before = int(alice.info()["food"])
        alice.cmd("mp train")
        alice.wait_for(
            lambda s: s["tc_train"] == 1 and s["food"] == food_before - 50,
            "Alice retains full build/train control after partner drop",
        )
        ref_a, ax0, ay0, _, _ = parse_move_ack(alice.cmd("mp move 3 3"))
        wait_unit_moved(alice, ref_a, ax0, ay0)
        wait_unit_moved(carol, ref_a, ax0, ay0)

        # Carol surrenders/self-destructs -> Alice wins cleanly
        carol.cmd("mp selfdestruct")
        a_end = alice.wait_for(lambda s: s["gameover"] == 1, "Alice gameover", timeout=15.0)
        c_end = carol.wait_for(lambda s: s["gameover"] == 1, "Carol gameover", timeout=15.0)
        assert a_end["victory"] == 1, f"Alice should win: {a_end}"
        assert c_end["victory"] == 0, f"Carol should lose: {c_end}"
    finally:
        carol.stop()
        bob.stop()
        alice.stop()


# ---------------------------------------------------------------------------
# Scenario 4: Decentralized Online Room Code (WebRTC P2P) + Co-op (2 real instances)
# ---------------------------------------------------------------------------
def scenario_online_webrtc_p2p(work_dir: Path, skip_online: bool) -> None:
    if skip_online:
        raise SkipScenario("--skip-online passed")

    port = 34640
    alice, bob = spawn_instances(["alice", "bob"], work_dir)
    try:
        alice.cmd("mp name AliceHost")
        bob.cmd("mp name BobP2P")

        alice.cmd(f"mp host {port} online")
        st_a = alice.wait_for(
            lambda s: s["hosting"] == 1
            and s["connected"] == 1
            and s["slot"] == 1
            and str(s.get("room", "-")) != "-",
            "Alice Online P2P room created",
            timeout=20.0,
        )
        room_code = str(st_a["room"])
        assert re.match(r"^[A-Z]+-\d{4}$", room_code), f"bad room code: {room_code}"

        # Wait briefly for signaling broker registration
        time.sleep(1.5)

        alice.cmd("mp slots 2")
        alice.cmd("mp size 72")
        alice.cmd("mp slot 2 cpu")
        alice.cmd("mp team 1 1")
        alice.cmd("mp team 2 2")

        # Bob joins strictly by Room Code (no IP, no port!)
        bob.cmd(f"mp joinroom {room_code}")
        try:
            st_b = bob.wait_for(
                lambda s: s["connected"] == 1 and s["peers"] == 2,
                f"Bob joined room {room_code} via WebRTC P2P",
                timeout=25.0,
            )
        except AssertionError as exc:
            # Distinguish public MQTT signaling outage / offline sandbox from game bug
            log_text = alice.log_tail(40) + "\n" + bob.log_tail(40)
            if "broker" in log_text.lower() or "signaling" in log_text.lower():
                raise SkipScenario(f"public signaling broker unreachable ({exc})")
            raise

        transport = str(st_b.get("transport", ""))
        assert transport.startswith("Online_P2P"), (
            f"expected Online_P2P transport, got `{transport}` (state={st_b})"
        )

        # Bob joins Co-op Slot 1 alongside TCP host Alice!
        bob.cmd("mp claim 1")
        for inst in (alice, bob):
            inst.wait_for(
                lambda s: s["slot"] == 1 and s["slot1_owners"] == 2,
                f"{inst.name} sees WebRTC+TCP Co-op on Slot 1",
            )

        # Bidirectional chat over WebRTC DataChannel
        bob.cmd("mp chat coop P2P partner checking in!")
        alice.cmd("mp chat all Host acknowledging P2P partner!")
        alice.wait_chat(
            lambda c: c.channel == CHAT_COOP and "P2P partner checking in!" in c.text,
            "Alice receives WebRTC Co-op chat",
        )
        bob.wait_chat(
            lambda c: c.channel == CHAT_ALL and "Host acknowledging P2P partner!" in c.text,
            "Bob receives Host chat over WebRTC",
        )

        # Ready up & start Co-op vs AI match
        alice.cmd("mp ready 1")
        bob.cmd("mp ready 1")
        alice.wait_for(lambda s: s["ready"] == 2, "both WebRTC Co-op players ready")
        alice.cmd("mp start")
        for inst in (alice, bob):
            st = inst.wait_for(
                lambda s: s["menu"] == MENU_MP_GAME
                and s["slot"] == 1
                and s["my_alive"] >= 4,
                f"{inst.name} entered WebRTC Co-op match",
                timeout=25.0,
            )
            assert st["ptype"] == PTYPE_HUMAN, f"AI hijack in WebRTC Co-op: {st}"
            assert st["alive_mask"] == "11", f"unexpected alive_mask: {st}"

        # Bob (WebRTC P2P client) issues train + move; Alice (TCP host) observes both!
        start_food = int(alice.info()["food"])
        bob.cmd("mp train")
        for inst in (alice, bob):
            inst.wait_for(
                lambda s: s["tc_train"] == 1 and s["food"] == start_food - 50,
                f"{inst.name} sees WebRTC P2P villager train synced",
            )
        ref_v, vx0, vy0, _, _ = parse_move_ack(bob.cmd("mp move 4 0"))
        wait_unit_moved(bob, ref_v, vx0, vy0)
        wait_unit_moved(alice, ref_v, vx0, vy0)
        assert_unit_sync(alice, bob, ref_v)

        # Drive to consistent end state across TCP host + WebRTC peer
        bob.cmd("mp selfdestruct")
        a_end = alice.wait_for(lambda s: s["gameover"] == 1, "Alice gameover", timeout=15.0)
        b_end = bob.wait_for(lambda s: s["gameover"] == 1, "Bob gameover", timeout=15.0)
        assert a_end["victory"] == 0 and b_end["victory"] == 0, (
            f"both Co-op partners should lose to AI: a={a_end} b={b_end}"
        )
        assert a_end["alive_mask"] == "01" and b_end["alive_mask"] == "01", (
            f"alive_mask mismatch: a={a_end['alive_mask']} b={b_end['alive_mask']}"
        )
    finally:
        bob.stop()
        alice.stop()


# ---------------------------------------------------------------------------
# Scenario 5: Lobby Settings Sync, Ready Reset, & Host Slot Controls (2 instances)
# ---------------------------------------------------------------------------
def scenario_lobby_sync_controls(work_dir: Path) -> None:
    port = 34650
    alice, bob = spawn_instances(["alice", "bob"], work_dir)
    try:
        alice.cmd("mp name HostAlice")
        bob.cmd("mp name ClientBob")

        alice.cmd(f"mp host {port}")
        alice.wait_for(lambda s: s["hosting"] == 1 and s["slot"] == 1, "Alice hosting")
        alice.cmd("mp slots 4")

        bob.cmd(f"mp join 127.0.0.1 {port}")
        bob.wait_for(
            lambda s: s["connected"] == 1 and s["peers"] == 2 and s["slot"] == 2,
            "Bob connected on Slot 2",
        )

        # Both ready up
        alice.cmd("mp ready 1")
        bob.cmd("mp ready 1")
        bob.wait_for(lambda s: s["ready"] == 2, "both ready before change")

        # Host changes map size and age -> Client receives updates AND ready resets!
        alice.cmd("mp size 96")
        alice.cmd("mp age 3")
        bob.wait_for(
            lambda s: s["width"] == 96 and s["age"] == 3 and s["ready"] == 0,
            "Bob synced size=96, age=3 and ready reset to 0",
        )

        # Host shrinks slot count to 3
        alice.cmd("mp slots 3")
        bob.wait_for(lambda s: s["slots"] == 3, "Bob synced slots=3")

        # Host turns Bob's occupied Slot 2 into CPU -> Bob's claim is released (slot=0)
        alice.cmd("mp slot 2 cpu")
        bob.wait_for(lambda s: s["slot"] == 0, "Bob released from CPU slot 2")

        # Host closes Slot 2 -> Bob trying to claim closed Slot 2 MUST be ignored
        alice.cmd("mp slot 2 closed")
        time.sleep(0.3)
        bob.cmd("mp claim 2")
        time.sleep(0.4)
        assert bob.info()["slot"] == 0, f"Bob should not claim closed slot: {bob.info()}"

        # Host re-opens Slot 2 -> Bob can claim it again cleanly
        alice.cmd("mp slot 2 open")
        time.sleep(0.3)
        bob.cmd("mp claim 2")
        bob.wait_for(lambda s: s["slot"] == 2, "Bob reclaimed re-opened Slot 2")
        alice.wait_for(lambda s: s["peers"] == 2, "Alice still connected cleanly")
    finally:
        bob.stop()
        alice.stop()


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run multi-instance Dawn of Antiquity multiplayer test suite."
    )
    parser.add_argument(
        "scenarios",
        nargs="*",
        help="Optional scenario names to run (default: all).",
    )
    parser.add_argument(
        "--skip-online",
        action="store_true",
        help="Skip the WebRTC P2P online room-code scenario (for offline runs).",
    )
    parser.add_argument(
        "--keep-artifacts",
        action="store_true",
        help="Keep per-instance logs/snapshots in build/mp-suite even on success.",
    )
    args = parser.parse_args()

    if not BINARY.exists():
        print(f"ERROR: {BINARY} not found. Run ./build.sh first.", file=sys.stderr)
        return 2

    all_scenarios: List[Tuple[str, str, Callable[[Path], None]]] = [
        (
            "tcp_1v1",
            "Direct TCP/IP 1v1 (connect, lobby sync, chat, train/move sync, gameover)",
            scenario_tcp_1v1,
        ),
        (
            "coop_shared_slot",
            "Co-op 3-instance (Slot 1 shared vs Human+AI+Closed, channel isolation, shared orders, gameover)",
            scenario_coop_shared_slot,
        ),
        (
            "coop_disconnect",
            "Co-op mid-game partner disconnect resilience & victory completion",
            scenario_coop_disconnect,
        ),
        (
            "online_webrtc_p2p",
            "Online Room Code (WebRTC P2P) + Co-op with TCP Host + gameover",
            lambda wd: scenario_online_webrtc_p2p(wd, args.skip_online),
        ),
        (
            "lobby_sync_controls",
            "Lobby settings sync, ready reset, and host slot lock/unlock controls",
            scenario_lobby_sync_controls,
        ),
    ]

    selected = all_scenarios
    if args.scenarios:
        want = set(args.scenarios)
        selected = [s for s in all_scenarios if s[0] in want]
        unknown = want - {s[0] for s in all_scenarios}
        if unknown:
            print(f"ERROR: unknown scenario(s): {', '.join(sorted(unknown))}", file=sys.stderr)
            print("Available:", ", ".join(s[0] for s in all_scenarios), file=sys.stderr)
            return 2

    if RUN_ROOT.exists():
        shutil.rmtree(RUN_ROOT, ignore_errors=True)
    RUN_ROOT.mkdir(parents=True, exist_ok=True)

    passed = 0
    failed = 0
    skipped = 0
    suite_t0 = time.monotonic()

    print(f"=== Dawn of Antiquity Multi-Instance Multiplayer Suite ({len(selected)} scenarios) ===")
    for name, desc, fn in selected:
        scen_dir = RUN_ROOT / name
        scen_dir.mkdir(parents=True, exist_ok=True)
        t0 = time.monotonic()
        print(f"\n[RUN ] {name}: {desc}", flush=True)
        try:
            fn(scen_dir)
            dt = time.monotonic() - t0
            print(f"[PASS] {name} ({dt:.1f}s)", flush=True)
            passed += 1
            if not args.keep_artifacts:
                shutil.rmtree(scen_dir, ignore_errors=True)
        except SkipScenario as exc:
            dt = time.monotonic() - t0
            print(f"[SKIP] {name} ({dt:.1f}s): {exc}", flush=True)
            skipped += 1
        except Exception as exc:
            dt = time.monotonic() - t0
            print(f"[FAIL] {name} ({dt:.1f}s): {exc}", file=sys.stderr, flush=True)
            failed += 1

    total_dt = time.monotonic() - suite_t0
    print(
        f"\n=== Summary: {passed} passed, {skipped} skipped, {failed} failed "
        f"({total_dt:.1f}s total) ==="
    )
    if failed == 0 and not args.keep_artifacts:
        shutil.rmtree(RUN_ROOT, ignore_errors=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
