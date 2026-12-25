# SVD Peripherals view for Eclipse

A small plug-in for Eclipse CDT and IDEs based on it, such as e2 studio. It works with GDB Hardware Debugging
sessions, whatever GDB server they use, and adds:

- a view with the core registers and the peripheral registers of a CMSIS-SVD file, for reading and writing
- a button that stops and resumes the cores of a multi-core chip together

Tested with Eclipse 2024-09 and 2026-09, pyOCD and a simulated Renesas RA8P1, not yet in e2 studio itself. It
needs Java 17 or newer.

## Install

1. Close the IDE.
2. Copy `svdview_1.2.0.jar` into the `dropins` folder next to the program (`e2studio.exe`). Create the folder if it
   does not exist, and delete older versions of the jar.
3. Start the IDE and open **Window > Show View > Other... > SVD Peripherals**. If it is not listed, start the IDE
   once with `-clean`.

To remove the plug-in, delete the jar.

## Registers

Click **Open SVD** and select the file of the chip. For the RA8P1 it is `SVD\R7KA8P1AD.svd` in the
`Renesas.RA_DFP` pack. The choice is remembered.

- The values are read at every stop. Those that changed are red.
- To write, stop the program and double-click the value, or press F2. Enter writes, Esc cancels. Numbers can be
  `0x1F`, `31` or `0b11111`. Writing a bit field keeps the other bits of the register.
- The register is read back after writing. A message above the table tells if it did not take the value.
- Registers that change when they are read (receive data, FIFOs) are only read after a double-click.
- The `_NS` copies of peripherals are hidden. The view menu can show them.

Writes go straight to the chip. Some registers of the RA8P1 are protected: for the clock registers, first write
`0xA501` to `SYSC.PRCR_S`, and `0xA500` afterwards.

## Link cores

For chips with one debug session per core, such as the RA8P1 with the
[dual-core setup](../ra8p1-dual-core/README.md). The button is off at first, and its state is remembered. It also
works while the view is closed.

- When one core stops, at a breakpoint or by Suspend, the others stop too. Resume works the same way.
- A single step only moves the core that is stepped. A step over code that waits for another core does not end:
  press Suspend, then Resume.
- The cores are linked through GDB, not by the hardware, so the others stop a few milliseconds later or more.
- All running debug sessions are linked. Switch the button off to debug two separate boards.

Problems are reported in the Error Log view as "Link cores: cannot ...".

## Build

The jar in this folder is built from these sources. To build it again, with a JDK and an Eclipse with CDT:

```bash
./build.sh <eclipse folder>/plugins
```

The version comes from `META-INF/MANIFEST.MF`.
