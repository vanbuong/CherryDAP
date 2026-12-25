"""pyOCD user script: debug both cores of a Renesas RA8P1 (Cortex-M85 + Cortex-M33).

Selected by pyocd-dual.yaml. Written for pyOCD 0.45.1. The M85 is core 0 (GDB port 3333), the M33 is
core 1 (GDB port 3334).

The M33 has no power until the M85 program starts it, and it loses its debug settings at every chip reset.
So this script switches the M33 on when pyOCD connects and after every reset, and makes it wait in front of
its first instruction. R_BSP_SecondaryCoreStart() / R_BSP_CPU1_Start() in the M85 program ends the wait.
"""

import functools
import logging
import sys
import threading
import time

from pyocd.core import exceptions
from pyocd.core.target import Target
from pyocd.coresight.ap import AccessPort, APv1Address
from pyocd.coresight.cortex_m_v8m import CortexM_v8M
from pyocd.utility.timeout import Timeout

LOG = logging.getLogger("pyocd.ra8p1_dual")

# Normally None. If the M33 starts at the wrong address when it is debugged, enter the start address of its
# program here (for example 0x02080000): it is then set before the M33 is switched on. Change the copy next to
# new-dual-launch.ps1 and run that script again, because it overwrites the one in the PyOCD folder.
M33_VECTOR_TABLE = None

M85, M33 = 0, 1                     # core numbers
M85_AP, M33_AP = APv1Address(0), APv1Address(2)

# CPU_CTRL registers, always accessed through the M85's access port.
CPU1INITVTOR = 0x4000F044           # 32 bit: vector table of the M33
CPU1WAITCR = 0x4000F054             # 8 bit: 1 = wait in front of the first instruction
CPU1ACTCSR = 0x4000F064             # 16 bit: 0xA501 = switch on, bit 7 = is on
ACT = 0x80

XPSR = 16                           # register index

# Keeps M33 accesses out of the time in which a chip reset has switched it off.
_lock = threading.RLock()


def _exclusive(method):
    @functools.wraps(method)
    def wrapper(*args, **kwargs):
        with _lock:
            return method(*args, **kwargs)
    return wrapper


def _bus(target):
    return target.aps.get(M85_AP) or AccessPort.create(target.dp, M85_AP)


def _is_on(target):
    return bool(_bus(target).read_memory(CPU1ACTCSR, 16) & ACT)


def _switch_on(target):
    """Switch the M33 on and let it wait. Does nothing if it is on already."""
    if _is_on(target):
        return
    bus = _bus(target)
    if M33_VECTOR_TABLE is not None:
        bus.write_memory(CPU1INITVTOR, M33_VECTOR_TABLE, 32)
    bus.write_memory(CPU1WAITCR, 1, 8)
    bus.write_memory(CPU1ACTCSR, 0xA501, 16)
    with Timeout(0.5) as timeout:
        while timeout.check():
            if _is_on(target):
                return
    raise exceptions.DebugError("the M33 cannot be switched on")


class DualM85(CortexM_v8M):
    """Core 0. A reset stops the M85 first, so that the M33 waits again before the M85 program can start it."""

    _dual_nested = False

    @_exclusive
    def reset_and_halt(self, reset_type=None):
        self._dual_nested = True
        try:
            super().reset_and_halt(reset_type)
        finally:
            self._dual_nested = False

    @_exclusive
    def reset(self, reset_type=None):
        if not self._dual_nested:
            self.reset_and_halt(reset_type)
            self.resume()
            return
        super().reset(reset_type)
        m33 = self.session.target.cores.get(M33)
        if m33 is not None:
            try:
                m33.dual_refresh()
            except exceptions.Error as err:
                LOG.warning("The M33 is not available after the reset: %s", err)


class DualM33(CortexM_v8M):
    """Core 1, which can also be off or waiting."""

    _dual_waiting = False           # on, but not started by the M85 program yet
    _dual_stopped = False           # what GDB believes; a new chip reset must not change it
    _dual_vector_catch = 0

    def dual_attach(self):
        self._dual_waiting = bool(_bus(self.session.target).read_memory(CPU1WAITCR, 8) & 1)

    @_exclusive
    def dual_refresh(self):
        """Repair everything a chip reset has destroyed, then tell whether the M33 is waiting."""
        target = self.session.target
        if not _is_on(target):
            LOG.info("Chip reset: the M33 waits again until the M85 program starts it")
            _switch_on(target)
            self._dual_waiting = True
            self._dual_restore()
        elif not self.read_memory(self.DHCSR) & self.C_DEBUGEN:
            LOG.info("Chip reset: the M85 program has already started the M33")
            self._dual_waiting = False
            self._dual_restore()
        if self._dual_waiting and (not _bus(target).read_memory(CPU1WAITCR, 8) & 1
                                   or self.read_memory(self.DHCSR) & self.S_RETIRE_ST):
            LOG.info("The M85 program has started the M33")
            self._dual_waiting = False
        return self._dual_waiting

    def _dual_restore(self):
        """Write the debug settings again: the M33 has lost them together with its power."""
        self._run_token += 1        # forget cached registers
        self.write_memory(self.DHCSR, self.DBGKEY | self.C_DEBUGEN | (self.C_HALT if self._dual_stopped else 0))
        self.write_memory(self.DEMCR, self.DEMCR_TRCENA)
        super().set_vector_catch(self._dual_vector_catch)
        if self.fpb is not None and self.fpb.enabled:
            self.fpb.enable()
            for point in self.fpb.hw_breakpoints:
                self.ap.write_memory(point.comp_register_addr, (point.addr & ~1) | 1 if point.enabled else 0)
        if self.dwt is not None:
            used = [w for w in self.dwt.watchpoints if w.func != 0]
            points = [(w.addr, w.size, self.dwt.WATCH_TYPE_TO_FUNCT[w.func]) for w in used]
            for watch in used:
                watch.func = 0
                self.dwt.watchpoint_used -= 1
            for point in points:
                self.dwt.set_watchpoint(*point)
        self.flush()

    def set_vector_catch(self, enable_mask):
        self._dual_vector_catch = enable_mask
        super().set_vector_catch(enable_mask)

    # ---- state ----

    @_exclusive
    def get_state(self):
        waiting = self.dual_refresh()
        state = super().get_state()
        if waiting:
            # The core may or may not report "halted" while it waits: rely on what was asked for.
            return Target.State.HALTED if self._dual_stopped else Target.State.RUNNING
        self._dual_stopped = state == Target.State.HALTED
        return state

    @_exclusive
    def halt(self):
        self.dual_refresh()
        self._dual_stopped = True
        super().halt()

    @_exclusive
    def resume(self):
        super().resume()
        self._dual_stopped = False

    def step(self, *args, **kwargs):
        with _lock:
            if self.dual_refresh():
                self._run_token += 1
                return              # nothing to execute yet
        super().step(*args, **kwargs)

    @_exclusive
    def is_debug_trap(self):
        # GDB must see a normal stop, also after a "step" that could not do anything.
        return self.dual_refresh() or super().is_debug_trap()

    @_exclusive
    def get_halt_reason(self):
        return Target.HaltReason.DEBUG if self.dual_refresh() else super().get_halt_reason()

    @_exclusive
    def reset(self, reset_type=None):
        LOG.warning("Reset ignored: only the M85 session can reset the chip")

    @_exclusive
    def reset_and_halt(self, reset_type=None):
        LOG.warning("Reset ignored: only the M85 session can reset the chip. The M33 is only stopped")
        self.halt()

    @_exclusive
    def disconnect(self, resume=True):
        if _is_on(self.session.target):
            super().disconnect(resume)

    # ---- registers ----

    def _dual_no_registers(self):
        """While the M33 waits and does not report "halted", its registers cannot be accessed."""
        return self.dual_refresh() and super().get_state() != Target.State.HALTED

    @_exclusive
    def _base_read_core_registers_raw(self, reg_list):
        if self._dual_no_registers():
            return [0x01000000 if reg == XPSR else 0 for reg in reg_list]
        return super()._base_read_core_registers_raw(reg_list)

    @_exclusive
    def _base_write_core_registers_raw(self, reg_list, data_list):
        if not self._dual_no_registers():
            super()._base_write_core_registers_raw(reg_list, data_list)


def _with_power(name):
    """Memory access of the M33: if it fails because a chip reset has switched the M33 off, repair and repeat."""
    original = getattr(CortexM_v8M, name)

    @functools.wraps(original)
    def access(self, *args, **kwargs):
        with _lock:
            try:
                return original(self, *args, **kwargs)
            except exceptions.TransferError:
                if _is_on(self.session.target):
                    raise
            self.dual_refresh()
            return original(self, *args, **kwargs)
    return access


for _name in ("read_memory", "write_memory", "read_memory_block8", "write_memory_block8",
              "read_memory_block32", "write_memory_block32"):
    setattr(DualM33, _name, _with_power(_name))


def _watch_servers(target):
    """Report when debuggers can connect, and let pyOCD end with the debug sessions."""
    servers = target.session.gdbservers
    while len(servers) < len(target.cores) or not all(server.is_alive() for server in servers.values()):
        time.sleep(0.1)
    # The launch group in e2 studio waits for this line. Eclipse only looks at stdout, not at pyOCD's log.
    sys.stdout.write("Ready to debug: %s\n" % " and ".join(
        "%s on port %d" % ("M33" if core == M33 else "M85", server.port) for core, server in sorted(servers.items())))
    sys.stdout.flush()

    # pyOCD ends when both GDB servers have ended. Do not wait for a core that no debugger is connected to.
    while True:
        time.sleep(0.5)
        if not all(server.is_alive() for server in servers.values()):
            for server in servers.values():
                if server.is_alive() and not server.client_sessions:
                    server.stop(wait=False)


# ---- called by pyOCD ----

def will_init_target(target, init_sequence):
    # pyOCD's own connection sequence instead of the one from the pack: it retries.
    target.dp.connect_debug_port_hook = lambda: False

    # The pack does not say that the M33 is behind access port 2.
    device = target._pack_device
    info = device.processors_map["CPU1"]
    info.ap_address = M33_AP
    device.processors_ap_map[M33_AP] = info

    def switch_on():
        try:
            _switch_on(target)
        except exceptions.Error as err:
            LOG.error("Only the M85 can be debugged: %s", err)

    def cores_found():
        # The M33 is only stopped when a debugger connects to it. Otherwise it would never run in a session
        # that debugs the M85 alone.
        if target.session.options.get("connect_mode") != "attach":
            target.cores[M85].halt()
        threading.Thread(target=_watch_servers, args=(target,), daemon=True).start()

    def extend(sequence):
        return sequence.insert_before("find_aps", ("switch_on_m33", switch_on))

    init_sequence.wrap_task("discovery", extend)
    init_sequence.replace_task("halt_on_connect", cores_found)


def will_start_debug_core(core):
    if core.core_number == M85:
        core.__class__ = DualM85
    elif core.core_number == M33:
        core.__class__ = DualM33
        core.dual_attach()
