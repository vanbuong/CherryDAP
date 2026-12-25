package svdview;

import java.util.concurrent.RejectedExecutionException;

import org.eclipse.cdt.dsf.concurrent.DsfRunnable;
import org.eclipse.cdt.dsf.debug.service.IRunControl.IResumedDMEvent;
import org.eclipse.cdt.dsf.debug.service.IRunControl.ISuspendedDMEvent;
import org.eclipse.cdt.dsf.service.DsfServiceEventHandler;
import org.eclipse.cdt.dsf.service.DsfSession;

/** Tells the view when one debugger session stops or continues. Public because CDT calls it by reflection. */
public final class Events {
	private final DsfSession session;
	private final Runnable suspended, resumed;

	Events(DsfSession session, Runnable suspended, Runnable resumed) {
		this.session = session;
		this.suspended = suspended;
		this.resumed = resumed;
		run(() -> session.addServiceEventListener(this, null));
	}

	String id() {
		return session.getId();
	}

	void dispose() {
		if (DsfSession.isSessionActive(session.getId()))
			run(() -> {
				if (DsfSession.isSessionActive(session.getId()))
					session.removeServiceEventListener(this);
			});
	}

	private void run(Runnable r) {
		try {
			session.getExecutor().execute(new DsfRunnable() {
				@Override
				public void run() {
					r.run();
				}
			});
		} catch (RejectedExecutionException e) {
			// the session is shutting down
		}
	}

	@DsfServiceEventHandler
	public void eventDispatched(ISuspendedDMEvent e) {
		suspended.run();
	}

	@DsfServiceEventHandler
	public void eventDispatched(IResumedDMEvent e) {
		resumed.run();
	}
}
