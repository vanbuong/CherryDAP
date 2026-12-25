package svdview;

import java.util.LinkedHashMap;
import java.util.LinkedList;
import java.util.Map;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.TimeUnit;

import org.eclipse.cdt.dsf.concurrent.DataRequestMonitor;
import org.eclipse.cdt.dsf.concurrent.DsfRunnable;
import org.eclipse.cdt.dsf.concurrent.RequestMonitor;
import org.eclipse.cdt.dsf.datamodel.DataModelInitializedEvent;
import org.eclipse.cdt.dsf.datamodel.IDMContext;
import org.eclipse.cdt.dsf.debug.service.IRunControl;
import org.eclipse.cdt.dsf.debug.service.IRunControl.IExecutionDMContext;
import org.eclipse.cdt.dsf.debug.service.IRunControl.IResumedDMEvent;
import org.eclipse.cdt.dsf.debug.service.IRunControl.ISuspendedDMEvent;
import org.eclipse.cdt.dsf.debug.service.IRunControl.StateChangeReason;
import org.eclipse.cdt.dsf.debug.service.IStack.IFrameDMContext;
import org.eclipse.cdt.dsf.service.DsfServiceEventHandler;
import org.eclipse.cdt.dsf.service.DsfServicesTracker;
import org.eclipse.cdt.dsf.service.DsfSession;
import org.eclipse.cdt.dsf.service.DsfSession.SessionEndedListener;
import org.eclipse.cdt.dsf.service.DsfSession.SessionStartedListener;
import org.eclipse.core.runtime.Adapters;
import org.eclipse.core.runtime.CoreException;
import org.eclipse.core.runtime.IStatus;
import org.eclipse.core.runtime.Platform;
import org.eclipse.core.runtime.Status;
import org.eclipse.core.runtime.preferences.IEclipsePreferences;
import org.eclipse.core.runtime.preferences.InstanceScope;
import org.eclipse.debug.core.ILaunch;
import org.eclipse.debug.core.ILaunchConfiguration;
import org.eclipse.debug.internal.ui.viewers.model.provisional.ITreeModelViewer;
import org.eclipse.debug.ui.IDebugUIConstants;
import org.eclipse.debug.ui.IDebugView;
import org.eclipse.jface.viewers.ISelection;
import org.eclipse.jface.viewers.IStructuredSelection;
import org.eclipse.jface.viewers.TreePath;
import org.eclipse.jface.viewers.TreeSelection;
import org.eclipse.jface.viewers.TreeViewer;
import org.eclipse.swt.widgets.Display;
import org.eclipse.swt.widgets.TreeItem;
import org.eclipse.ui.IStartup;
import org.eclipse.ui.IWorkbenchWindow;
import org.eclipse.ui.PlatformUI;
import org.osgi.framework.FrameworkUtil;
import org.osgi.service.prefs.BackingStoreException;

/**
 * Stops and continues all debug sessions together, for chips with several cores: each core has its own session. A
 * single step only moves the core that is stepped.
 */
public final class Link implements IStartup, SessionStartedListener, SessionEndedListener {
	private static final String LINKED = "linkCores", SET_RESUME = "org.eclipse.cdt.debug.gdbjtag.core.setResume";
	private static final int TRIES = 40, PAUSE = 50, SHOW_TRIES = 20, SHOW_PAUSE = 150; // ms
	private static final IEclipsePreferences SETTINGS = InstanceScope.INSTANCE.getNode("svdview");
	private static Link instance;

	/** One debug session. The fields are guarded by the Link. */
	public final class Core {
		private final DsfSession session;
		private IExecutionDMContext context;
		/** The launch has done its own stops and starts. Before that, they do not concern the other cores. */
		private boolean ready;
		private boolean running, stepping;
		/** What was asked from this core because of another one: TRUE to run, FALSE to stop, null for nothing. */
		private Boolean asked;

		private Core(DsfSession session) {
			this.session = session;
		}

		@DsfServiceEventHandler
		public void eventDispatched(DataModelInitializedEvent e) {
			// The launch's own "resume" can be reported a little later: ran() handles that.
			if (!resumesAtStart())
				synchronized (Link.this) {
					ready = true;
				}
		}

		@DsfServiceEventHandler
		public void eventDispatched(ISuspendedDMEvent e) {
			stopped(this, e.getDMContext(), e.getReason());
		}

		@DsfServiceEventHandler
		public void eventDispatched(IResumedDMEvent e) {
			ran(this, e.getDMContext(), e.getReason());
		}

		private boolean resumesAtStart() {
			ILaunch launch = (ILaunch) session.getModelAdapter(ILaunch.class);
			ILaunchConfiguration c = launch == null ? null : launch.getLaunchConfiguration();
			try {
				return c != null && c.getAttribute(SET_RESUME, false);
			} catch (CoreException e) {
				return false;
			}
		}

		private void execute(Runnable r, int delay) {
			DsfRunnable task = new DsfRunnable() {
				@Override
				public void run() {
					if (DsfSession.isSessionActive(session.getId()))
						r.run();
				}
			};
			try {
				session.getExecutor().schedule(task, delay, TimeUnit.MILLISECONDS);
			} catch (RejectedExecutionException e) {
				// the session is shutting down
			}
		}
	}

	private final Map<String, Core> cores = new LinkedHashMap<>();
	private boolean linked = SETTINGS.getBoolean(LINKED, false);
	/** The last thing that the user or the program did: run or stop. */
	private boolean run;
	/** Counts the stops, so that an old request to show a core is dropped. */
	private int stop;

	static synchronized Link get() {
		if (instance == null) {
			instance = new Link();
			DsfSession.addSessionStartedListener(instance);
			DsfSession.addSessionEndedListener(instance);
		}
		return instance;
	}

	/** Eclipse creates its own object for this, but only one must listen to the sessions. */
	@Override
	public void earlyStartup() {
		get();
	}

	synchronized boolean linked() {
		return linked;
	}

	synchronized void link(boolean on) {
		linked = on;
		cores.values().forEach(c -> c.asked = null);
		SETTINGS.putBoolean(LINKED, on);
		try {
			SETTINGS.flush();
		} catch (BackingStoreException e) {
			log("Cannot save the settings", e);
		}
	}

	@Override
	public void sessionStarted(DsfSession session) {
		Core core = new Core(session);
		synchronized (this) {
			cores.put(session.getId(), core);
		}
		core.execute(() -> session.addServiceEventListener(core, null), 0);
	}

	@Override
	public synchronized void sessionEnded(DsfSession session) {
		cores.remove(session.getId());
	}

	private synchronized void stopped(Core core, IExecutionDMContext context, StateChangeReason reason) {
		boolean step = core.stepping, answer = Boolean.FALSE.equals(core.asked) && reason != StateChangeReason.BREAKPOINT
				&& reason != StateChangeReason.WATCHPOINT;
		core.context = context;
		core.running = core.stepping = false;
		if (Boolean.FALSE.equals(core.asked))
			core.asked = null;
		if (!core.ready || !linked || step && reason == StateChangeReason.STEP)
			return;
		if (!answer) {
			run = false;
			if (follow())
				show(core.session.getId(), ++stop, SHOW_TRIES);
			return;
		}
		follow();
	}

	private synchronized void ran(Core core, IExecutionDMContext context, StateChangeReason reason) {
		boolean answer = Boolean.TRUE.equals(core.asked);
		core.context = context;
		core.running = true;
		core.stepping = reason == StateChangeReason.STEP;
		if (answer)
			core.asked = null;
		if (!core.ready) {
			core.ready = core.resumesAtStart();
			return;
		}
		if (!linked || core.stepping)
			return;
		if (!answer)
			run = true;
		follow();
	}

	/**
	 * Brings all cores into the wanted state. This also corrects a core that got the opposite request while it was
	 * still busy with the last one.
	 */
	private boolean follow() {
		boolean any = false;
		for (Core c : cores.values())
			if (c.ready && c.running != run && !c.stepping && c.asked == null) {
				c.asked = run;
				boolean go = run;
				c.execute(() -> request(c, go, TRIES), 0);
				any = true;
			}
		return any;
	}

	/** In the thread of the session. */
	private void request(Core core, boolean go, int tries) {
		DsfServicesTracker tracker = new DsfServicesTracker(FrameworkUtil.getBundle(Link.class).getBundleContext(),
				core.session.getId());
		IRunControl control = tracker.getService(IRunControl.class);
		tracker.dispose();
		IExecutionDMContext context;
		synchronized (this) {
			context = core.context;
			if (core.asked == null || core.asked != go)
				return;
			if (control == null || context == null || control.isSuspended(context) != go) {
				core.asked = null; // nothing to do any more
				return;
			}
		}
		DataRequestMonitor<Boolean> can = new DataRequestMonitor<>(core.session.getExecutor(), null) {
			@Override
			protected void handleCompleted() {
				RequestMonitor end = new RequestMonitor(core.session.getExecutor(), null) {
					@Override
					protected void handleCompleted() {
						if (!isSuccess())
							failed(core, go, getStatus());
					}
				};
				if (!isSuccess())
					failed(core, go, getStatus());
				else if (getData() && go)
					control.resume(context, end);
				else if (getData())
					control.suspend(context, end);
				else if (tries > 0) // busy
					core.execute(() -> request(core, go, tries - 1), PAUSE);
				else
					failed(core, go, Status.error("the debugger does not accept the command"));
			}
		};
		if (go)
			control.canResume(context, can);
		else
			control.canSuspend(context, can);
	}

	/**
	 * Eclipse selects one of the stopped cores in the Debug view, which can be the one that was only stopped along with
	 * the other. Select the core that was the cause.
	 */
	private void show(String cause, int number, int tries) {
		Display display = PlatformUI.getWorkbench().getDisplay();
		if (display.isDisposed())
			return;
		display.asyncExec(() -> display.timerExec(SHOW_PAUSE, () -> {
			boolean all, done = false;
			synchronized (this) {
				if (stop != number || run || !linked || !cores.containsKey(cause))
					return;
				all = cores.values().stream().noneMatch(c -> c.ready && c.running);
			}
			for (IWorkbenchWindow w : PlatformUI.getWorkbench().getWorkbenchWindows())
				if (w.getActivePage() != null
						&& w.getActivePage().findView(IDebugUIConstants.ID_DEBUG_VIEW) instanceof IDebugView v
						&& v.getViewer() instanceof ITreeModelViewer viewer && viewer instanceof TreeViewer tree)
					done |= frame(tree.getSelection(), cause) || select(viewer, tree.getTree().getItems(), cause);
			if (!(done && all) && tries > 0) // a core that stops later can take the selection
				show(cause, number, tries - 1);
		}));
	}

	private static boolean frame(ISelection s, String session) {
		return s instanceof IStructuredSelection l && frame(l.getFirstElement(), session);
	}

	private static boolean frame(Object element, String session) {
		IDMContext c = element == null ? null : Adapters.adapt(element, IDMContext.class);
		return c instanceof IFrameDMContext && c.getSessionId().equals(session);
	}

	/** Selects the first stack frame of the session, if the Debug view already shows it. */
	private static boolean select(ITreeModelViewer viewer, TreeItem[] items, String session) {
		for (TreeItem i : items) {
			if (frame(i.getData(), session)) {
				LinkedList<Object> path = new LinkedList<>();
				for (TreeItem p = i; p != null; p = p.getParentItem())
					path.addFirst(p.getData());
				return viewer.trySelection(new TreeSelection(new TreePath(path.toArray())), true, true);
			}
			if (select(viewer, i.getItems(), session))
				return true;
		}
		return false;
	}

	private void failed(Core core, boolean go, IStatus why) {
		synchronized (this) {
			core.asked = null;
		}
		ILaunch launch = (ILaunch) core.session.getModelAdapter(ILaunch.class);
		String name = launch == null || launch.getLaunchConfiguration() == null ? "a debug session"
				: launch.getLaunchConfiguration().getName();
		log("Link cores: cannot " + (go ? "continue " : "stop ") + name + ": " + why.getMessage(), why.getException());
	}

	private static void log(String text, Throwable e) {
		Platform.getLog(Link.class).log(new Status(IStatus.WARNING, "svdview", text, e));
	}
}
