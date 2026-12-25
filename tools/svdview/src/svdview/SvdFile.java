package svdview;

import java.io.BufferedInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.regex.Pattern;

import javax.xml.stream.XMLInputFactory;
import javax.xml.stream.XMLStreamConstants;
import javax.xml.stream.XMLStreamException;
import javax.xml.stream.XMLStreamReader;

import svdview.Model.Field;
import svdview.Model.Group;
import svdview.Model.Node;
import svdview.Model.Register;

/** Reads a CMSIS-SVD file. */
final class SvdFile {
	/** Receive data and FIFO registers. The SVD files of Renesas do not mark them with readAction. */
	private static final Pattern ON_REQUEST = Pattern
			.compile("(F?RDR.*|SSIFRDR|SPDR.*|ICDRR|ADFIFODR\\d*|(C|D\\d)FIFO[HL]*|JBRDR|IPC\\dRXD\\d|PDDRRCH\\d+)");

	final String device;
	final List<Group> peripherals = new ArrayList<>();
	private final Map<String, El> sources = new HashMap<>();

	/** One XML element with its text and children. */
	private static final class El {
		String tag, from, text = "";
		final List<El> kids = new ArrayList<>();

		El kid(String t) {
			for (El e : kids)
				if (e.tag.equals(t))
					return e;
			return null;
		}

		String get(String t) {
			El e = kid(t);
			return e == null || e.text.isEmpty() ? null : e.text;
		}
	}

	private record Defaults(int size, String access) {
		Defaults with(El e) {
			String s = e.get("size"), a = e.get("access");
			return new Defaults(s == null ? size : (int) number(s), a == null ? access : a);
		}
	}

	static SvdFile read(Path file) throws IOException {
		try (InputStream in = new BufferedInputStream(Files.newInputStream(file), 1 << 16)) {
			XMLInputFactory f = XMLInputFactory.newDefaultFactory();
			f.setProperty(XMLInputFactory.SUPPORT_DTD, false);
			f.setProperty(XMLInputFactory.IS_SUPPORTING_EXTERNAL_ENTITIES, false);
			return new SvdFile(f.createXMLStreamReader(in));
		} catch (XMLStreamException | RuntimeException e) {
			throw new IOException("not a usable SVD file. " + String.valueOf(e.getMessage()).replaceAll("\\s+", " "), e);
		}
	}

	private SvdFile(XMLStreamReader x) throws XMLStreamException {
		El head = new El();
		boolean root = false;
		while (x.hasNext()) {
			if (x.next() != XMLStreamConstants.START_ELEMENT)
				continue;
			String tag = x.getLocalName();
			if (!root) {
				if (!tag.equals("device"))
					throw new XMLStreamException("the file does not start with <device>");
				root = true;
			} else if (tag.equals("peripheral")) {
				peripheral(element(x), new Defaults(32, "read-write").with(head));
			} else if (!tag.equals("peripherals")) {
				head.kids.add(element(x));
			}
		}
		if (peripherals.isEmpty())
			throw new XMLStreamException("no peripherals found");
		String n = head.get("name");
		device = n == null ? "unknown device" : n;
		sources.clear();
		peripherals.sort(Comparator.comparing((Group g) -> g.name, SvdFile::natural));
	}

	private static El element(XMLStreamReader x) throws XMLStreamException {
		El e = new El();
		e.tag = x.getLocalName();
		e.from = x.getAttributeValue(null, "derivedFrom");
		StringBuilder b = new StringBuilder();
		while (true) {
			int t = x.next();
			if (t == XMLStreamConstants.START_ELEMENT)
				e.kids.add(element(x));
			else if (t == XMLStreamConstants.CHARACTERS || t == XMLStreamConstants.CDATA)
				b.append(x.getText());
			else if (t == XMLStreamConstants.END_ELEMENT)
				break;
		}
		if (e.kids.isEmpty())
			e.text = b.toString().trim();
		return e;
	}

	/** Adds what is missing in e from the element it is derived from. */
	private static void derive(El e, El from) {
		if (from == null)
			return;
		for (El k : from.kids)
			if (e.kid(k.tag) == null)
				e.kids.add(k);
	}

	private void peripheral(El e, Defaults d) {
		if (e.from != null)
			derive(e, sources.get(e.from));
		sources.put(e.get("name"), e);
		d = d.with(e);
		long base = number(e.get("baseAddress"));
		int[] dim = dim(e);
		String[] index = indices(e, dim[0]);
		for (int i = 0; i < Math.max(1, dim[0]); i++) {
			String name = name(e, index, i);
			Group g = new Group(name, e.get("description"), base + (long) i * dim[1], name.endsWith("_NS"));
			registers(e.kid("registers"), g, g.address, "", d);
			peripherals.add(g);
		}
	}

	private void registers(El list, Node to, long base, String prefix, Defaults d) {
		if (list == null)
			return;
		for (El e : list.kids) {
			boolean cluster = e.tag.equals("cluster");
			if (!cluster && !e.tag.equals("register"))
				continue;
			if (e.from != null)
				for (El o : list.kids)
					if (o != e && o.tag.equals(e.tag) && e.from.endsWith(String.valueOf(o.get("name"))))
						derive(e, o);
			Defaults own = d.with(e);
			String offset = e.get("addressOffset");
			long at = base + (offset == null ? 0 : number(offset));
			int[] dim = dim(e);
			String[] index = indices(e, dim[0]);
			for (int i = 0; i < Math.max(1, dim[0]); i++) {
				String name = name(e, index, i), about = e.get("description");
				if (about != null && dim[0] > 0)
					about = about.replace("%s", index[i]);
				long address = at + (long) i * dim[1];
				if (cluster) {
					Group g = new Group(name, about, address, false);
					registers(e, g, address, prefix + name + "_", own);
					to.add(g);
					continue;
				}
				Register r = new Register(name, about, address, own.size, own.access,
						e.get("readAction") != null || ON_REQUEST.matcher(name).matches());
				fields(e.kid("fields"), r, own.access);
				to.add(r);
			}
		}
		to.children.sort(Comparator.comparingLong(n -> n instanceof Register r ? r.address : ((Group) n).address));
	}

	private static void fields(El list, Register r, String access) {
		if (list == null)
			return;
		for (El e : list.kids) {
			int lsb, width;
			String range = e.get("bitRange");
			if (range != null) {
				String[] p = range.replaceAll("[\\[\\]\\s]", "").split(":");
				lsb = Integer.parseInt(p[1]);
				width = Integer.parseInt(p[0]) - lsb + 1;
			} else if (e.get("lsb") != null) {
				lsb = (int) number(e.get("lsb"));
				width = (int) number(e.get("msb")) - lsb + 1;
			} else {
				lsb = (int) number(e.get("bitOffset"));
				width = e.get("bitWidth") == null ? 1 : (int) number(e.get("bitWidth"));
			}
			Map<Long, String> names = new HashMap<>();
			for (El v : e.kids) {
				if (!v.tag.equals("enumeratedValues"))
					continue;
				for (El one : v.kids) {
					String value = one.get("value"), n = one.get("name"), about = one.get("description");
					if (value == null || value.toLowerCase().contains("x") && !value.toLowerCase().startsWith("0x"))
						continue;
					// Renesas uses the number itself as name; the description then says what it means.
					boolean plain = n == null || n.matches("[0-9_]+|0x[0-9A-Fa-f]+|Others");
					names.put(number(value), (plain && about != null ? about : n == null ? "" : n).replaceAll("\\s+", " "));
				}
			}
			int[] dim = dim(e);
			String[] index = indices(e, dim[0]);
			String a = e.get("access");
			for (int i = 0; i < Math.max(1, dim[0]); i++)
				r.add(new Field(name(e, index, i), e.get("description"), lsb + i * dim[1], width, a == null ? access : a, names));
		}
		r.children.sort(Comparator.comparingInt(n -> -((Field) n).lsb));
	}

	private static int[] dim(El e) {
		String n = e.get("dim"), step = e.get("dimIncrement");
		return n == null ? new int[] { 0, 0 } : new int[] { (int) number(n), step == null ? 0 : (int) number(step) };
	}

	/** dimIndex can be a list (A,B), a number range (0-3, 00-07) or a letter range (A-B). */
	static String[] indices(El e, int n) {
		String[] out = new String[n];
		String text = e.get("dimIndex");
		String[] list = text == null ? new String[0] : text.split("\\s*,\\s*");
		String[] range = text == null ? new String[0] : text.split("\\s*-\\s*");
		for (int i = 0; i < n; i++) {
			if (list.length == n && !(n == 1 && range.length == 2))
				out[i] = list[i];
			else if (range.length == 2 && range[0].matches("\\d+"))
				out[i] = String.format("%0" + range[0].length() + "d", Integer.parseInt(range[0]) + i);
			else if (range.length == 2 && range[0].matches("[A-Za-z]"))
				out[i] = String.valueOf((char) (range[0].charAt(0) + i));
			else
				out[i] = Integer.toString(i);
		}
		return out;
	}

	private static String name(El e, String[] index, int i) {
		String n = String.valueOf(e.get("name"));
		return index.length == 0 ? n : n.contains("%s") ? n.replace("%s", index[i]) : n + index[i];
	}

	static long number(String s) {
		s = s.trim().toLowerCase();
		if (s.startsWith("0x"))
			return Long.parseUnsignedLong(s.substring(2), 16);
		if (s.startsWith("#") || s.startsWith("0b"))
			return Long.parseLong(s.substring(s.startsWith("#") ? 1 : 2), 2);
		return Long.parseLong(s);
	}

	/** PORT2 before PORT10. */
	static int natural(String a, String b) {
		int i = 0, j = 0;
		while (i < a.length() && j < b.length()) {
			if (Character.isDigit(a.charAt(i)) && Character.isDigit(b.charAt(j))) {
				int p = i, q = j;
				while (i < a.length() && Character.isDigit(a.charAt(i)))
					i++;
				while (j < b.length() && Character.isDigit(b.charAt(j)))
					j++;
				int c = Long.compare(Long.parseLong(a.substring(p, i)), Long.parseLong(b.substring(q, j)));
				if (c != 0)
					return c;
			} else if (a.charAt(i) != b.charAt(j)) {
				return Character.compare(a.charAt(i), b.charAt(j));
			} else {
				i++;
				j++;
			}
		}
		return Integer.compare(a.length() - i, b.length() - j);
	}
}
