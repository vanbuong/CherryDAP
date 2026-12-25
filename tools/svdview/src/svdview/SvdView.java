package svdview;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Map;

import org.eclipse.cdt.dsf.datamodel.IDMContext;
import org.eclipse.cdt.dsf.service.DsfSession;
import org.eclipse.cdt.dsf.service.DsfSession.SessionEndedListener;
import org.eclipse.core.runtime.Adapters;
import org.eclipse.core.runtime.IProgressMonitor;
import org.eclipse.core.runtime.IStatus;
import org.eclipse.core.runtime.Status;
import org.eclipse.core.runtime.jobs.Job;
import org.eclipse.core.runtime.preferences.IEclipsePreferences;
import org.eclipse.core.runtime.preferences.InstanceScope;
import org.eclipse.debug.ui.DebugUITools;
import org.eclipse.debug.ui.IDebugUIConstants;
import org.eclipse.debug.ui.contexts.DebugContextEvent;
import org.eclipse.debug.ui.contexts.IDebugContextListener;
import org.eclipse.debug.ui.contexts.IDebugContextService;
import org.eclipse.jface.action.Action;
import org.eclipse.jface.action.IAction;
import org.eclipse.jface.action.IToolBarManager;
import org.eclipse.jface.viewers.CellEditor;
import org.eclipse.jface.viewers.ColumnViewerEditor;
import org.eclipse.jface.viewers.ColumnViewerEditorActivationEvent;
import org.eclipse.jface.viewers.ColumnViewerEditorActivationStrategy;
import org.eclipse.jface.viewers.ComboBoxCellEditor;
import org.eclipse.jface.viewers.EditingSupport;
import org.eclipse.jface.viewers.ISelection;
import org.eclipse.jface.viewers.IStructuredSelection;
import org.eclipse.jface.viewers.ITableColorProvider;
import org.eclipse.jface.viewers.ITableLabelProvider;
import org.eclipse.jface.viewers.ITreeContentProvider;
import org.eclipse.jface.viewers.ITreeViewerListener;
import org.eclipse.jface.viewers.LabelProvider;
import org.eclipse.jface.viewers.TextCellEditor;
import org.eclipse.jface.viewers.TreeExpansionEvent;
import org.eclipse.jface.viewers.TreeViewer;
import org.eclipse.jface.viewers.TreeViewerColumn;
import org.eclipse.jface.viewers.TreeViewerEditor;
import org.eclipse.jface.viewers.Viewer;
import org.eclipse.jface.viewers.ViewerCell;
import org.eclipse.jface.viewers.ViewerFilter;
import org.eclipse.swt.SWT;
import org.eclipse.swt.custom.CCombo;
import org.eclipse.swt.events.KeyEvent;
import org.eclipse.swt.graphics.Color;
import org.eclipse.swt.graphics.Image;
import org.eclipse.swt.graphics.Point;
import org.eclipse.swt.layout.GridData;
import org.eclipse.swt.layout.GridLayout;
import org.eclipse.swt.widgets.Composite;
import org.eclipse.swt.widgets.Display;
import org.eclipse.swt.widgets.FileDialog;
import org.eclipse.swt.widgets.Text;
import org.eclipse.swt.widgets.TreeColumn;
import org.eclipse.ui.IPartListener2;
import org.eclipse.ui.IWorkbenchPartReference;
import org.eclipse.ui.part.ViewPart;
import org.osgi.service.prefs.BackingStoreException;

import svdview.Model.Core;
import svdview.Model.CoreRegister;
import svdview.Model.Field;
import svdview.Model.Group;
import svdview.Model.Node;
import svdview.Model.Register;
import svdview.Model.Value;

/** Shows core and peripheral registers in any debug session that is based on CDT and GDB. */
public class SvdView extends ViewPart implements IDebugContextListener, SessionEndedListener {
	private static final String FILE = "svdFile", ALIASES = "showAliases";
	private static final int NAME = 0, VALUE = 1, ADDRESS = 2, ACCESS = 3, DESCRIPTION = 4;

	private final IEclipsePreferences settings = InstanceScope.INSTANCE.getNode("svdview");
	private final Core core = new Core();
	private final List<Node> roots = new ArrayList<>(List.of(core));
	private Display display;
	private TreeViewer viewer;
	private Text search;
	private String wanted = "", file = "No SVD file: click Open SVD", state = "no debug session";
	/** Shown instead of the file until the next stop. */
	private String note = "";
	private boolean aliases, stopped;
	/** Column of the last mouse click, or -1 after a key. */
	private int clicked = -1;
	private IDMContext context;
	private Events events;
	private int stop;
	/** Nothing is read while the view is behind another one, so that it does not slow down stepping. */
	private final IPartListener2 visibility = new IPartListener2() {
		@Override
		public void partVisible(IWorkbenchPartReference ref) {
			if (ref.getPart(false) == SvdView.this)
				read(false);
		}
	};
	/** Registers that are only read on request keep their value until the target stops again. */
	private final List<Register> requested = new ArrayList<>();

	@Override
	public void createPartControl(Composite parent) {
		display = parent.getDisplay();
		aliases = settings.getBoolean(ALIASES, false);
		GridLayout layout = new GridLayout();
		layout.marginWidth = layout.marginHeight = 0;
		parent.setLayout(layout);
		search = new Text(parent, SWT.SEARCH | SWT.ICON_CANCEL | SWT.BORDER);
		search.setMessage("Peripheral or register, for example PORT0 or SCKDIVCR");
		search.setLayoutData(new GridData(SWT.FILL, SWT.CENTER, true, false));
		Runnable apply = this::filter;
		search.addModifyListener(e -> display.timerExec(300, apply));
		tree(parent);
		toolbar();
		describe();
		DsfSession.addSessionEndedListener(this);
		IDebugContextService service = service();
		service.addDebugContextListener(this);
		getSite().getPage().addPartListener(visibility);
		select(service.getActiveContext());
		String path = settings.get(FILE, "");
		if (!path.isEmpty())
			open(Path.of(path));
	}

	private void tree(Composite parent) {
		viewer = new TreeViewer(parent, SWT.FULL_SELECTION | SWT.H_SCROLL | SWT.V_SCROLL | SWT.MULTI);
		viewer.getTree().setLayoutData(new GridData(SWT.FILL, SWT.FILL, true, true));
		viewer.getTree().setHeaderVisible(true);
		viewer.getTree().setLinesVisible(true);
		String[] titles = { "Name", "Value", "Address", "Access", "Description" };
		int[] widths = { 230, 210, 100, 90, 420 };
		for (int i = 0; i < titles.length; i++) {
			TreeViewerColumn column = new TreeViewerColumn(viewer, SWT.LEFT);
			TreeColumn c = column.getColumn();
			c.setText(titles[i]);
			c.setWidth(widths[i]);
			if (i == VALUE) {
				c.setToolTipText("Double-click a value or press F2 to change it, Enter writes it, Esc cancels");
				column.setEditingSupport(new Editing());
			}
		}
		viewer.setUseHashlookup(true);
		viewer.setContentProvider(new Content());
		viewer.setLabelProvider(new Labels());
		viewer.addFilter(new ViewerFilter() {
			@Override
			public boolean select(Viewer v, Object parent, Object element) {
				return shown((Node) element);
			}
		});
		viewer.addTreeListener(new ITreeViewerListener() {
			@Override
			public void treeExpanded(TreeExpansionEvent e) {
				display.asyncExec(() -> read(false));
			}

			@Override
			public void treeCollapsed(TreeExpansionEvent e) {
				// nothing to read
			}
		});
		TreeViewerEditor.create(viewer, new ColumnViewerEditorActivationStrategy(viewer) {
			@Override
			protected boolean isEditorActivationEvent(ColumnViewerEditorActivationEvent e) {
				return e.eventType == ColumnViewerEditorActivationEvent.PROGRAMMATIC; // only edit() starts an editor
			}
		}, ColumnViewerEditor.DEFAULT);
		viewer.getTree().addListener(SWT.MouseDown, e -> {
			ViewerCell cell = viewer.getCell(new Point(e.x, e.y));
			clicked = cell == null ? -1 : cell.getColumnIndex();
		});
		viewer.getTree().addListener(SWT.KeyDown, e -> {
			clicked = -1;
			if (e.keyCode == SWT.F2 && viewer.getStructuredSelection().getFirstElement() instanceof Node n)
				edit(n);
		});
		viewer.addDoubleClickListener(e -> {
			Object o = ((IStructuredSelection) e.getSelection()).getFirstElement();
			boolean change = clicked == VALUE && !(o instanceof Group) && !(o instanceof Core);
			if (o instanceof Register r && r.onRequest && r.readable && !(change && r.writable())) {
				requested.add(r);
				read(List.of(r), false, true, () -> {
					// nothing else to do
				});
			} else if (change && o instanceof Node n) {
				edit(n);
			} else if (o != null) {
				viewer.setExpandedState(o, !viewer.getExpandedState(o));
				read(false);
			}
		});
		viewer.setInput(roots);
	}

	private void toolbar() {
		Action open = new Action("Open SVD") {
			@Override
			public void run() {
				FileDialog d = new FileDialog(getSite().getShell(), SWT.OPEN);
				d.setText("Open SVD file");
				d.setFilterExtensions(new String[] { "*.svd;*.xml", "*.*" });
				String path = d.open();
				if (path != null)
					open(Path.of(path));
			}
		};
		open.setToolTipText("Choose the SVD file that describes the peripherals");
		Action refresh = new Action("Refresh") {
			@Override
			public void run() {
				note("");
				read(true);
			}
		};
		refresh.setToolTipText("Read all visible registers again");
		Action all = new Action("Show duplicate _NS peripherals", IAction.AS_CHECK_BOX) {
			@Override
			public void run() {
				aliases = isChecked();
				settings.putBoolean(ALIASES, aliases);
				save();
				viewer.refresh();
			}
		};
		all.setChecked(aliases);
		Action link = new Action("Link cores", IAction.AS_CHECK_BOX) {
			@Override
			public void run() {
				Link.get().link(isChecked());
			}
		};
		link.setChecked(Link.get().linked());
		link.setToolTipText("Stop and continue all debug sessions together, for chips with several cores");
		IToolBarManager bar = getViewSite().getActionBars().getToolBarManager();
		bar.add(open);
		bar.add(refresh);
		bar.add(link);
		getViewSite().getActionBars().getMenuManager().add(all);
	}

	private IDebugContextService service() {
		return DebugUITools.getDebugContextManager().getContextService(getSite().getWorkbenchWindow());
	}

	private void save() {
		try {
			settings.flush();
		} catch (BackingStoreException e) {
			Status s = new Status(IStatus.WARNING, "svdview", "Cannot save the settings", e);
			org.eclipse.core.runtime.Platform.getLog(SvdView.class).log(s);
		}
	}

	private void describe() {
		if (!viewer.getTree().isDisposed())
			setContentDescription((note.isEmpty() ? file : note) + "   |   " + state);
	}

	private void note(String text) {
		note = text;
		describe();
	}

	/** Loads an SVD file in the background and remembers it for this workspace. */
	public void open(Path path) {
		note = "";
		file = "Loading " + path.getFileName() + " ...";
		describe();
		Job job = new Job("Loading SVD file") {
			@Override
			protected IStatus run(IProgressMonitor monitor) {
				SvdFile svd = null;
				String problem = null;
				try {
					if (!Files.isRegularFile(path))
						throw new IOException("the file does not exist");
					svd = SvdFile.read(path);
				} catch (IOException e) {
					problem = e.getMessage();
				}
				SvdFile loaded = svd;
				String text = problem == null
						? loaded.device + ": " + loaded.peripherals.size() + " peripherals (" + path.getFileName() + ")"
						: "Cannot load " + path + ": " + problem;
				display.asyncExec(() -> {
					if (viewer.getTree().isDisposed())
						return;
					file = text;
					describe();
					if (loaded != null) {
						roots.clear();
						roots.add(core);
						roots.addAll(loaded.peripherals);
						viewer.refresh();
						settings.put(FILE, path.toString());
						save();
						filter();
					}
				});
				return Status.OK_STATUS;
			}
		};
		job.schedule();
	}

	// ---- search ----

	private void filter() {
		if (viewer.getTree().isDisposed())
			return;
		wanted = search.getText().trim().toUpperCase(Locale.ROOT);
		viewer.refresh();
		List<Node> left = roots.stream().filter(this::shown).toList();
		if (wanted.length() > 1 && left.size() <= 5)
			left.forEach(n -> viewer.setExpandedState(n, true));
		read(false);
	}

	private boolean matches(Node n) {
		return n.name.toUpperCase(Locale.ROOT).contains(wanted);
	}

	private boolean shown(Node n) {
		if (n instanceof Group g && g.alias && !aliases)
			return false;
		if (wanted.isEmpty() || n instanceof Field)
			return true;
		for (Node p = n; p != null; p = p.parent)
			if (matches(p))
				return true;
		if (n instanceof Group || n instanceof Core)
			for (Node k : n.children)
				if (shown(k))
					return true;
		return false;
	}

	// ---- reading ----

	private void read(boolean fresh) {
		read(fresh, () -> {
			// nothing else to do
		});
	}

	private void read(boolean fresh, Runnable then) {
		if (viewer.getTree().isDisposed() || !getSite().getPage().isPartVisible(this))
			return;
		List<Register> list = new ArrayList<>();
		boolean cpu = false;
		for (Object o : viewer.getVisibleExpandedElements()) {
			cpu |= o == core;
			if (o instanceof Group g)
				for (Node k : g.children)
					if (k instanceof Register r && r.readable && !r.onRequest && shown(r))
						list.add(r);
		}
		read(list, cpu, fresh, then);
	}

	private void read(List<Register> list, boolean cpu, boolean fresh, Runnable then) {
		int now = stop;
		Target.read(context, list, cpu, fresh, result -> display.asyncExec(() -> {
			show(result, now);
			if (now == stop && !viewer.getTree().isDisposed())
				then.run();
		}));
	}

	private void show(Target.Result result, int at) {
		if (viewer.getTree().isDisposed() || at != stop && result.state == Target.State.STOPPED)
			return; // a later stop is already being read
		state = switch (result.state) {
		case NO_SESSION -> "no debug session";
		case RUNNING -> "target is running";
		case STOPPED -> "target is stopped";
		};
		stopped = result.state == Target.State.STOPPED;
		describe();
		List<Node> changed = new ArrayList<>();
		result.memory.forEach((r, v) -> {
			r.value = v instanceof Long n ? n : null;
			r.set(r.value == null ? "cannot be read" : r.hex(r.value), at);
			changed.add(r);
			changed.addAll(r.children);
		});
		if (result.core != null)
			core(result.core, at, changed);
		viewer.update(changed.toArray(), null);
	}

	private void core(Map<String, String> values, int at, List<Node> changed) {
		List<String> known = core.children.stream().map(n -> n.name).toList();
		if (!known.equals(List.copyOf(values.keySet()))) {
			core.children.clear();
			values.keySet().forEach(n -> core.add(new CoreRegister(n)));
			viewer.refresh(core);
		}
		for (Node n : core.children) {
			((CoreRegister) n).set(values.get(n.name), at);
			changed.add(n);
		}
	}

	// ---- writing ----

	/** Why a value cannot be changed, or null if it can. */
	private String refusal(Node n) {
		if (n instanceof CoreRegister && n.name.matches("[sdq]\\d+"))
			return "floating point registers cannot be changed here";
		if (n instanceof Register r && !r.writable())
			return "read-only";
		if (n instanceof Field f) {
			Register r = (Register) f.parent;
			if (!r.writable() || f.access.equals("read-only"))
				return "read-only";
			if (!r.readable || r.onRequest)
				return "write the whole register " + r.name + ", its other bits are not known";
		}
		return !(n instanceof Value || n instanceof Field) ? "not a register"
				: stopped ? null : events == null ? "start a debug session first" : "stop the program first";
	}

	private void edit(Node n) {
		String no = refusal(n);
		note(no == null ? "" : n.name + ": " + no);
		if (no == null) // later, because the tree still handles the mouse click
			display.asyncExec(() -> {
				if (!viewer.getTree().isDisposed())
					viewer.editElement(n, VALUE);
			});
	}

	private void write(Node n, String typed) {
		Register r = n instanceof Field f ? (Register) f.parent : n instanceof Register own ? own : null;
		Field f = n instanceof Field own ? own : null;
		int bits = f != null ? f.width : r != null ? r.bits : 32;
		long value;
		try {
			value = number(typed, bits);
		} catch (IllegalArgumentException e) {
			note(n.name + " was not written: " + e.getMessage());
			return;
		}
		if (r == null) {
			Target.writeCore(context, n.name, value, problem -> display.asyncExec(() -> written(n, problem, () -> {
				String now = ((CoreRegister) n).text;
				if (!now.equalsIgnoreCase("0x" + Long.toHexString(value)))
					note(n.name + ": wrote 0x" + Long.toHexString(value) + ", but it reads " + now);
			})));
			return;
		}
		long moved = f == null ? value : value << f.lsb, mask = f == null ? Model.ones(r.bits) : f.mask();
		Target.write(context, r, moved, mask, problem -> display.asyncExec(() -> {
			if (problem == null && (!r.readable || r.onRequest)) {
				r.clear();
				r.sent = r.hex(value);
				requested.add(r);
			}
			written(r, problem, () -> compare(n, r, moved, mask));
		}));
	}

	private void written(Node n, String problem, Runnable check) {
		if (viewer.getTree().isDisposed())
			return;
		if (problem != null) {
			String[] lines = problem.trim().split("\\R"); // CDT puts the whole command before the reason
			note(n.name + " was not written: " + lines[lines.length - 1]);
			return;
		}
		viewer.update(n, null);
		read(true, check); // everything visible, because registers can overlap or depend on each other
	}

	private void compare(Node n, Register r, long value, long mask) {
		long check = mask & r.comparable();
		if (r.value == null || r.onRequest || ((r.value ^ value) & check) == 0)
			return;
		List<String> keys = r.children.stream().filter(k -> ((Field) k).access.startsWith("write")).map(k -> k.name).toList();
		String wrote = n instanceof Field f ? f.text(value >>> f.lsb) : r.hex(value);
		String reads = n instanceof Field f ? f.text() : r.hex(r.value);
		note(n.name + ": wrote " + wrote + ", but it reads " + reads + ". "
				+ (n instanceof Field && !keys.isEmpty()
						? "Write the whole register " + r.name + " with " + String.join(", ", keys)
						: "The register may be write-protected or its module stopped"));
	}

	/** Reads 0x1F, 31, #11111 or 0b11111. Text after the number is ignored, it is the meaning in a list. */
	static long number(String typed, int bits) {
		String s = typed.trim().split("\\s+")[0].replace("_", "");
		long v;
		try {
			v = SvdFile.number(s);
		} catch (NumberFormatException | StringIndexOutOfBoundsException e) {
			throw new IllegalArgumentException("\"" + typed.trim() + "\" is not a number such as 0x1F, 31 or 0b11111");
		}
		if ((v & ~Model.ones(bits)) != 0)
			throw new IllegalArgumentException(s + " does not fit in " + bits + (bits == 1 ? " bit" : " bits"));
		return v;
	}

	/** Leaving an editor cancels it, so that only Enter writes to the target. */
	private static final class Line extends TextCellEditor {
		Line(Composite parent) {
			super(parent);
		}

		@Override
		protected void focusLost() {
			if (isActivated()) {
				fireCancelEditor();
				deactivate();
			}
		}
	}

	/** A list with the known values of a bit field; other numbers can be typed. */
	private static final class Choice extends ComboBoxCellEditor {
		Choice(Composite parent) {
			super(parent, new String[0]);
		}

		@Override
		protected Object doGetValue() {
			return ((CCombo) getControl()).getText();
		}

		@Override
		protected void doSetValue(Object value) {
			((CCombo) getControl()).setText((String) value);
		}

		@Override
		protected void doSetFocus() {
			super.doSetFocus();
			CCombo c = (CCombo) getControl();
			c.setSelection(new Point(0, c.getText().length())); // typing replaces the old value
		}

		@Override
		protected void focusLost() {
			if (isActivated()) {
				fireCancelEditor();
				deactivate();
			}
		}

		@Override
		protected void keyReleaseOccured(KeyEvent e) {
			if (e.character == '\t')
				focusLost();
			else
				super.keyReleaseOccured(e);
		}
	}

	private final class Editing extends EditingSupport {
		private final Line line = new Line(viewer.getTree());
		private final Choice choice = new Choice(viewer.getTree());

		Editing() {
			super(viewer);
		}

		@Override
		protected boolean canEdit(Object o) {
			return refusal((Node) o) == null;
		}

		@Override
		protected CellEditor getCellEditor(Object o) {
			if (!(o instanceof Field f) || f.names.isEmpty())
				return line;
			choice.setItems(f.names.keySet().stream().sorted().map(f::text).toArray(String[]::new));
			return choice;
		}

		@Override
		protected Object getValue(Object o) {
			return o instanceof Field f ? f.text() : o instanceof Register r && r.value == null ? "" : ((Value) o).text;
		}

		@Override
		protected void setValue(Object o, Object typed) {
			if (typed != null && !typed.toString().isBlank())
				write((Node) o, typed.toString());
		}
	}

	// ---- debug session ----

	@Override
	public void debugContextChanged(DebugContextEvent e) {
		select(e.getContext());
	}

	private void select(ISelection s) {
		Object o = s instanceof IStructuredSelection l ? l.getFirstElement() : null;
		IDMContext c = o == null ? null : Adapters.adapt(o, IDMContext.class);
		if (c == null)
			return; // keep the last thread, for example when the launch itself is selected
		context = c;
		DsfSession session = DsfSession.getSession(c.getSessionId());
		if (session != null && (events == null || !events.id().equals(session.getId()))) {
			if (events != null)
				events.dispose();
			clear();
			events = new Events(session, () -> display.asyncExec(() -> {
				stop++;
				note = "";
				requested.forEach(Register::clear);
				requested.clear();
				viewer.refresh();
				read(false);
			}), () -> display.asyncExec(() -> {
				stopped = false;
				state = "target is running";
				describe();
			}));
		}
		read(false);
	}

	@Override
	public void sessionEnded(DsfSession session) {
		Target.forget(session.getId());
		if (!display.isDisposed())
			display.asyncExec(() -> {
				if (events == null || !events.id().equals(session.getId()) || viewer.getTree().isDisposed())
					return;
				events = null;
				context = null;
				clear();
				stopped = false;
				note = "";
				state = "no debug session";
				describe();
			});
	}

	private void clear() {
		roots.forEach(SvdView::clear);
		viewer.refresh();
	}

	private static void clear(Node n) {
		if (n instanceof Value v)
			v.clear();
		if (!(n instanceof Register))
			n.children.forEach(SvdView::clear);
	}

	@Override
	public void setFocus() {
		viewer.getTree().setFocus();
	}

	@Override
	public void dispose() {
		getSite().getPage().removePartListener(visibility);
		service().removeDebugContextListener(this);
		DsfSession.removeSessionEndedListener(this);
		if (events != null)
			events.dispose();
		super.dispose();
	}

	private static final class Content implements ITreeContentProvider {
		@Override
		public Object[] getElements(Object input) {
			return ((List<?>) input).toArray();
		}

		@Override
		public Object[] getChildren(Object o) {
			return o instanceof Node n ? n.children.toArray() : ((List<?>) o).toArray();
		}

		@Override
		public Object getParent(Object o) {
			return ((Node) o).parent;
		}

		@Override
		public boolean hasChildren(Object o) {
			return o instanceof Core || !((Node) o).children.isEmpty();
		}
	}

	private static final class Labels extends LabelProvider implements ITableLabelProvider, ITableColorProvider {
		@Override
		public String getColumnText(Object o, int column) {
			Node n = (Node) o;
			return switch (column) {
			case NAME -> n instanceof Field f ? f.name + "  [" + (f.width > 1 ? f.lsb + f.width - 1 + ":" : "") + f.lsb + "]" : n.name;
			case VALUE -> value(n);
			case ADDRESS -> n instanceof Register r ? hex(r.address) : n instanceof Group g ? hex(g.address) : "";
			case ACCESS -> n instanceof Register r ? r.access : n instanceof Field f ? f.access : "";
			case DESCRIPTION -> n.description;
			default -> "";
			};
		}

		private static String value(Node n) {
			if (n instanceof Register r && r.text.isEmpty()) {
				String sent = r.sent.isEmpty() ? "" : ", wrote " + r.sent;
				return !r.readable ? "write-only" + sent
						: r.onRequest ? "double-click " + (r.writable() ? "name " : "") + "to read" + sent : "";
			}
			return n instanceof Value v ? v.text : n instanceof Field f ? f.text() : "";
		}

		private static String hex(long address) {
			return String.format("0x%08X", address);
		}

		@Override
		public Image getColumnImage(Object o, int column) {
			return null;
		}

		@Override
		public Color getForeground(Object o, int column) {
			return column == VALUE && o instanceof Value v && v.changed
					? DebugUITools.getPreferenceColor(IDebugUIConstants.PREF_CHANGED_DEBUG_ELEMENT_COLOR)
					: null;
		}

		@Override
		public Color getBackground(Object o, int column) {
			return null;
		}
	}
}
