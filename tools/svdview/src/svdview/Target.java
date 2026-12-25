package svdview;

import java.math.BigInteger;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.function.Consumer;

import org.eclipse.cdt.core.IAddress;
import org.eclipse.cdt.dsf.concurrent.CountingRequestMonitor;
import org.eclipse.cdt.dsf.concurrent.DataRequestMonitor;
import org.eclipse.cdt.dsf.concurrent.DsfExecutor;
import org.eclipse.cdt.dsf.concurrent.DsfRunnable;
import org.eclipse.cdt.dsf.concurrent.RequestMonitor;
import org.eclipse.cdt.dsf.datamodel.CompositeDMContext;
import org.eclipse.cdt.dsf.datamodel.DMContexts;
import org.eclipse.cdt.dsf.datamodel.IDMContext;
import org.eclipse.cdt.dsf.debug.service.ICachingService;
import org.eclipse.cdt.dsf.debug.service.IFormattedValues;
import org.eclipse.cdt.dsf.debug.service.IFormattedValues.FormattedValueDMContext;
import org.eclipse.cdt.dsf.debug.service.IFormattedValues.FormattedValueDMData;
import org.eclipse.cdt.dsf.debug.service.IMemory;
import org.eclipse.cdt.dsf.debug.service.IMemory.IMemoryDMContext;
import org.eclipse.cdt.dsf.debug.service.IRegisters;
import org.eclipse.cdt.dsf.debug.service.IRegisters.IRegisterDMContext;
import org.eclipse.cdt.dsf.debug.service.IRegisters.IRegisterDMData;
import org.eclipse.cdt.dsf.debug.service.IRegisters.IRegisterGroupDMContext;
import org.eclipse.cdt.dsf.debug.service.IRunControl;
import org.eclipse.cdt.dsf.debug.service.IRunControl.IExecutionDMContext;
import org.eclipse.cdt.dsf.debug.service.command.ICommandControlService;
import org.eclipse.cdt.dsf.mi.service.command.commands.CLICommand;
import org.eclipse.cdt.dsf.mi.service.command.commands.MIDataWriteMemoryBytes;
import org.eclipse.cdt.dsf.mi.service.command.output.MIInfo;
import org.eclipse.cdt.dsf.service.DsfServicesTracker;
import org.eclipse.cdt.dsf.service.DsfSession;
import org.eclipse.cdt.utils.Addr64;
import org.eclipse.debug.core.model.MemoryByte;
import org.osgi.framework.FrameworkUtil;

import svdview.Model.Register;

/** Reads memory and core registers of the stopped target through the CDT debugger services. */
final class Target {
	enum State {
		NO_SESSION, RUNNING, STOPPED
	}

	static final class Result {
		State state = State.NO_SESSION;
		/** Long, or null if the target could not read it. */
		final Map<Register, Object> memory = new ConcurrentHashMap<>();
		Map<String, String> core;
	}

	static final Object FAILED = new Object();
	private static final Set<String> PREPARED = ConcurrentHashMap.newKeySet();

	/** The result is delivered in the thread of the debugger session, or at once if there is none. */
	static void read(IDMContext context, List<Register> registers, boolean core, boolean fresh, Consumer<Result> done) {
		Result result = new Result();
		DsfSession session = context == null ? null : DsfSession.getSession(context.getSessionId());
		if (session == null) {
			done.accept(result);
			return;
		}
		try {
			session.getExecutor().execute(new DsfRunnable() {
				@Override
				public void run() {
					start(session, context, registers, core, fresh, result, done);
				}
			});
		} catch (java.util.concurrent.RejectedExecutionException e) { // the session is shutting down
			done.accept(result);
		}
	}

	private static void start(DsfSession session, IDMContext context, List<Register> registers, boolean core,
			boolean fresh, Result result, Consumer<Result> done) {
		DsfExecutor executor = session.getExecutor();
		DsfServicesTracker tracker = new DsfServicesTracker(FrameworkUtil.getBundle(Target.class).getBundleContext(),
				session.getId());
		IRunControl run = tracker.getService(IRunControl.class);
		IMemory memory = tracker.getService(IMemory.class);
		IExecutionDMContext thread = DMContexts.getAncestorOfType(context, IExecutionDMContext.class);
		IMemoryDMContext space = DMContexts.getAncestorOfType(context, IMemoryDMContext.class);
		if (run == null || memory == null || thread == null || space == null || !run.isSuspended(thread)) {
			result.state = run == null || thread == null ? State.NO_SESSION : State.RUNNING;
			tracker.dispose();
			done.accept(result);
			return;
		}
		result.state = State.STOPPED;
		if (fresh && memory instanceof ICachingService cache)
			cache.flushCache(space);
		CountingRequestMonitor all = new CountingRequestMonitor(executor, null) {
			@Override
			protected void handleCompleted() {
				tracker.dispose();
				done.accept(result);
			}
		};
		all.setDoneCount(registers.size() + (core ? 1 : 0));
		if (!registers.isEmpty())
			allowPeripherals(session, tracker.getService(ICommandControlService.class));
		// One request for each register: peripherals need the right access size.
		for (Register r : registers) {
			IAddress at = new Addr64(BigInteger.valueOf(r.address));
			memory.getMemory(space, at, 0, 1, r.bytes(), new DataRequestMonitor<MemoryByte[]>(executor, all) {
				@Override
				protected void handleCompleted() {
					result.memory.put(r, isSuccess() ? value(getData(), r.bytes()) : FAILED);
					all.done();
				}
			});
		}
		if (core) {
			IRegisters service = tracker.getService(IRegisters.class);
			if (service == null)
				all.done();
			else
				core(executor, service, context, result, all);
		}
	}

	/**
	 * GDB refuses every address that is missing in the memory map of the debug server, and pyOCD lists no peripherals
	 * there. GDB handles commands in order, so the reads that follow already work.
	 */
	private static void allowPeripherals(DsfSession session, ICommandControlService gdb) {
		if (gdb != null && PREPARED.add(session.getId()))
			gdb.queueCommand(new CLICommand<MIInfo>(gdb.getContext(), "set mem inaccessible-by-default off"),
					new DataRequestMonitor<MIInfo>(session.getExecutor(), null) {
						@Override
						protected void handleCompleted() {
							// if it fails, the registers show "cannot be read"
						}
					});
	}

	/**
	 * Writes the bits of mask, in one access with the size of the register. The other bits keep what the register holds
	 * at this moment. The result is null or the reason why it was not written.
	 */
	static void write(IDMContext context, Register r, long value, long mask, Consumer<String> done) {
		change(context, done, (session, tracker, end) -> {
			IMemoryDMContext space = DMContexts.getAncestorOfType(context, IMemoryDMContext.class);
			IMemory memory = tracker.getService(IMemory.class);
			ICommandControlService gdb = tracker.getService(ICommandControlService.class);
			if (space == null || memory == null || gdb == null) {
				end.accept("the debugger is not ready");
				return;
			}
			allowPeripherals(session, gdb);
			if (mask == Model.ones(r.bits)) {
				send(session, gdb, space, r, value, end);
				return;
			}
			if (memory instanceof ICachingService cache)
				cache.flushCache(space);
			memory.getMemory(space, new Addr64(BigInteger.valueOf(r.address)), 0, 1, r.bytes(),
					new DataRequestMonitor<MemoryByte[]>(session.getExecutor(), null) {
						@Override
						protected void handleCompleted() {
							Object now = isSuccess() ? value(getData(), r.bytes()) : FAILED;
							if (now instanceof Long old)
								send(session, gdb, space, r, old & ~mask | value, end);
							else
								end.accept("the other bits of the register cannot be read");
						}
					});
		});
	}

	/**
	 * IMemory.setMemory() is not used here because it reads the address again after the write, which can disturb a
	 * peripheral.
	 */
	private static void send(DsfSession session, ICommandControlService gdb, IMemoryDMContext space, Register r,
			long value, Consumer<String> end) {
		byte[] data = new byte[r.bytes()];
		for (int i = 0; i < data.length; i++)
			data[i] = (byte) (value >>> 8 * i);
		gdb.queueCommand(new MIDataWriteMemoryBytes(space, "0x" + Long.toHexString(r.address), data),
				new DataRequestMonitor<MIInfo>(session.getExecutor(), null) {
					@Override
					protected void handleCompleted() {
						end.accept(isSuccess() ? null : getStatus().getMessage());
					}
				});
	}

	static void writeCore(IDMContext context, String name, long value, Consumer<String> done) {
		change(context, done, (session, tracker, end) -> {
			IRegisters service = tracker.getService(IRegisters.class);
			if (service == null) {
				end.accept("the debugger is not ready");
				return;
			}
			DsfExecutor executor = session.getExecutor();
			coreRegisters(executor, service, context, list -> {
				IRegisterDMContext[] found = new IRegisterDMContext[1];
				CountingRequestMonitor names = new CountingRequestMonitor(executor, null) {
					@Override
					protected void handleCompleted() {
						if (found[0] == null)
							end.accept("the debugger does not know this register");
						else
							service.writeRegister(found[0], "0x" + Long.toHexString(value), IFormattedValues.HEX_FORMAT,
									new RequestMonitor(executor, null) {
										@Override
										protected void handleCompleted() {
											end.accept(isSuccess() ? null : getStatus().getMessage());
										}
									});
					}
				};
				names.setDoneCount(list.length);
				for (IRegisterDMContext one : list)
					service.getRegisterData(one, new DataRequestMonitor<IRegisterDMData>(executor, names) {
						@Override
						protected void handleCompleted() {
							if (isSuccess() && name.equals(getData().getName()))
								found[0] = one;
							names.done();
						}
					});
			});
		});
	}

	private interface Change {
		void start(DsfSession session, DsfServicesTracker tracker, Consumer<String> end);
	}

	/** Runs a change in the thread of the debugger session, but only while the target is stopped. */
	private static void change(IDMContext context, Consumer<String> done, Change change) {
		DsfSession session = context == null ? null : DsfSession.getSession(context.getSessionId());
		if (session == null) {
			done.accept("no debug session");
			return;
		}
		try {
			session.getExecutor().execute(new DsfRunnable() {
				@Override
				public void run() {
					DsfServicesTracker tracker = new DsfServicesTracker(
							FrameworkUtil.getBundle(Target.class).getBundleContext(), session.getId());
					Consumer<String> end = problem -> {
						tracker.dispose();
						done.accept(problem);
					};
					IRunControl run = tracker.getService(IRunControl.class);
					IExecutionDMContext thread = DMContexts.getAncestorOfType(context, IExecutionDMContext.class);
					if (run == null || thread == null || !run.isSuspended(thread))
						end.accept("the target is running");
					else
						change.start(session, tracker, end);
				}
			});
		} catch (java.util.concurrent.RejectedExecutionException e) { // the session is shutting down
			done.accept("no debug session");
		}
	}

	private static Object value(MemoryByte[] data, int bytes) {
		if (data == null || data.length < bytes)
			return FAILED;
		long v = 0;
		for (int i = 0; i < bytes; i++) {
			if (!data[i].isReadable())
				return FAILED;
			int at = data[i].isEndianessKnown() && data[i].isBigEndian() ? bytes - 1 - i : i;
			v |= (data[i].getValue() & 0xFFL) << (8 * at);
		}
		return v;
	}

	private static void core(DsfExecutor executor, IRegisters service, IDMContext context, Result result,
			CountingRequestMonitor all) {
		coreRegisters(executor, service, context, list -> {
			if (list.length == 0)
				all.done();
			else
				values(executor, service, list, result, all);
		});
	}

	private static void coreRegisters(DsfExecutor executor, IRegisters service, IDMContext context,
			Consumer<IRegisterDMContext[]> done) {
		IRegisterDMContext[] none = {};
		service.getRegisterGroups(context, new DataRequestMonitor<IRegisterGroupDMContext[]>(executor, null) {
			@Override
			protected void handleCompleted() {
				if (!isSuccess() || getData().length == 0) {
					done.accept(none);
					return;
				}
				IDMContext where = new CompositeDMContext(new IDMContext[] { getData()[0], context });
				service.getRegisters(where, new DataRequestMonitor<IRegisterDMContext[]>(executor, null) {
					@Override
					protected void handleCompleted() {
						done.accept(isSuccess() ? getData() : none);
					}
				});
			}
		});
	}

	private static void values(DsfExecutor executor, IRegisters service, IRegisterDMContext[] list, Result result,
			CountingRequestMonitor all) {
		String[] names = new String[list.length], values = new String[list.length];
		CountingRequestMonitor each = new CountingRequestMonitor(executor, null) {
			@Override
			protected void handleCompleted() {
				Map<String, String> core = new LinkedHashMap<>();
				for (int i = 0; i < names.length; i++)
					if (names[i] != null && !names[i].isEmpty())
						core.put(names[i], values[i] == null ? "not available" : values[i]);
				result.core = core;
				all.done();
			}
		};
		each.setDoneCount(list.length * 2);
		for (int n = 0; n < list.length; n++) {
			int i = n;
			service.getRegisterData(list[i], new DataRequestMonitor<IRegisterDMData>(executor, each) {
				@Override
				protected void handleCompleted() {
					if (isSuccess())
						names[i] = getData().getName();
					each.done();
				}
			});
			FormattedValueDMContext hex = service.getFormattedValueContext(list[i], IFormattedValues.HEX_FORMAT);
			service.getFormattedExpressionValue(hex, new DataRequestMonitor<FormattedValueDMData>(executor, each) {
				@Override
				protected void handleCompleted() {
					if (isSuccess())
						values[i] = getData().getFormattedValue();
					each.done();
				}
			});
		}
	}

	static void forget(String session) {
		PREPARED.remove(session);
	}

	private Target() {
	}
}
