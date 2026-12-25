package svdview;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;

/** Tree shown in the view: peripherals (and core register group), clusters, registers, fields. */
final class Model {
	static class Node {
		final String name, description;
		Node parent;
		final List<Node> children = new ArrayList<>();

		Node(String name, String description) {
			this.name = name;
			this.description = description == null ? "" : description.replaceAll("\\s+", " ").trim();
		}

		void add(Node n) {
			n.parent = this;
			children.add(n);
		}
	}

	/** A node whose value comes from the target. */
	static class Value extends Node {
		String text = "";
		boolean changed;
		private int stop;

		Value(String name, String description) {
			super(name, description);
		}

		/** @param stop counts how often the target stopped; a value is marked when it differs from an earlier stop. */
		void set(String now, int stop) {
			boolean differs = !text.isEmpty() && !text.equals(now);
			changed = stop == this.stop ? changed || differs : differs;
			this.stop = stop;
			text = now;
		}

		void clear() {
			text = "";
			changed = false;
		}
	}

	static final class Group extends Node {
		final long address;
		final boolean alias;

		Group(String name, String description, long address, boolean alias) {
			super(name, description);
			this.address = address;
			this.alias = alias;
		}
	}

	static final class Core extends Node {
		Core() {
			super("Core registers", "Registers of the CPU core");
			add(new Node("(shown when the target is stopped)", "")); // without a child it could not be expanded
		}
	}

	static final class CoreRegister extends Value {
		CoreRegister(String name) {
			super(name, "");
		}
	}

	static final class Register extends Value {
		final long address;
		final int bits;
		final boolean readable;
		/** Reading it can change the state of the peripheral, so only on request. */
		final boolean onRequest;
		final String access;
		Long value;
		/** What the user wrote, for registers that are not read back. */
		String sent = "";

		Register(String name, String description, long address, int bits, String access, boolean onRequest) {
			super(name, description);
			this.address = address;
			this.bits = bits;
			this.access = access;
			this.readable = !access.startsWith("write");
			this.onRequest = onRequest;
		}

		int bytes() {
			return Math.max(1, (bits + 7) / 8);
		}

		boolean writable() {
			return !access.equals("read-only");
		}

		String hex(long v) {
			return String.format("0x%0" + 2 * bytes() + "X", v);
		}

		/** The bits that must read back as they were written. */
		long comparable() {
			long all = 0;
			for (Node n : children)
				if (((Field) n).access.startsWith("read-") && !((Field) n).access.equals("read-only"))
					all |= ((Field) n).mask();
			return children.isEmpty() ? ones(bits) : all;
		}

		@Override
		void clear() {
			super.clear();
			value = null;
			sent = "";
		}
	}

	static final class Field extends Node {
		final int lsb, width;
		final String access;
		final Map<Long, String> names;

		Field(String name, String description, int lsb, int width, String access, Map<Long, String> names) {
			super(name, description);
			this.lsb = lsb;
			this.width = width;
			this.access = access;
			this.names = names;
		}

		long mask() {
			return ones(width) << lsb;
		}

		Long value() {
			Long v = ((Register) parent).value;
			return v == null ? null : (v >>> lsb) & ones(width);
		}

		String text() {
			Long v = value();
			return v == null ? "" : text(v);
		}

		String text(long v) {
			String s = width == 1 ? Long.toString(v) : "0x" + Long.toHexString(v).toUpperCase();
			String n = names.get(v);
			return n == null ? s : s + "  " + n;
		}
	}

	static long ones(int bits) {
		return bits >= 64 ? -1L : (1L << bits) - 1;
	}

	private Model() {
	}
}
