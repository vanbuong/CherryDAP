# Dual-core debugging of the Renesas RA8P1

Debugs the Cortex-M85 and the Cortex-M33 of an RA8P1 at the same time, with one pyOCD, any CMSIS-DAP probe and
e2 studio. For the wiring and the pyOCD and GDB versions, see
[Debugging a Renesas RA8P1](../../projects/esp32p4/README.md#debugging-a-renesas-ra8p1).

Tested with pyOCD 0.45.1 and Eclipse 2024-09 and 2026-09 against a simulated RA8P1, not yet on a board or in
e2 studio itself.

| File                  | Purpose |
|-----------------------|---------|
| `ra8p1_dual.py`       | pyOCD user script: switches the M33 on, lets it wait for the M85 and repairs its breakpoints after a chip reset |
| `pyocd-dual.yaml`     | pyOCD settings that select the script |
| `new-dual-launch.ps1` | Creates the e2 studio debug configurations and copies the other two files into the PyOCD folder |

The project needs one program per core, and the M85 program has to start the M33 with
`R_BSP_SecondaryCoreStart()`.

## Check the board

This needs no project. Copy `ra8p1_dual.py` and `pyocd-dual.yaml` into the folder of the PyOCD package, next to
`pyocd.exe`, and run there:

```bash
.\pyocd.exe commander --config=pyocd-dual.yaml -t r7ka8p1kf -c status -c "core 1" -c "read32 0xE000ED00"
```

The output has to show `Core 0`, `Core 1` and the value `410fd214`, which identifies the M33.

## Set up e2 studio

Build both projects, then run this with their folders, the M85 project first:

```bash
powershell -ExecutionPolicy Bypass -File new-dual-launch.ps1 "E:\workspace\demo_CPU0" "E:\workspace\demo_CPU1"
```

The script expects RT-Thread Studio in `E:\RT-ThreadStudio`. If yours is somewhere else, add `-PyOcd` with the folder
of `pyocd.exe` and `-Gdb` with the full path of `arm-none-eabi-gdb.exe`. The pack `Renesas.RA_DFP.6.4.0` has to be
next to the PyOCD folder.

It writes four launch files into the M85 project: `demo pyOCD`, `demo M85`, `demo M33` and the launch group
`demo dual-core`, which starts the other three.

## Debug

1. Select the M85 project, press F5 and start **demo dual-core** from the menu of the Debug button.
2. The M85 stops at `main`. The M33 is shown as running, but waits until the M85 program starts it.
3. Resume the M85. The M33 then stops at its own `main`.
4. To end everything, select the launch group in the Debug view and press Terminate. pyOCD ends too.

The **Link cores** button of the [SVD Peripherals plug-in](../svdview/README.md) stops and resumes both cores
together.

## Notes

- Starting only builds the M85 project. Build the M33 project first after changing it. Both programs are downloaded.
- Reset the chip from the M85 session (`monitor reset halt`). A reset from the M33 session is ignored.
- After a reset the M33 waits again and keeps its breakpoints. If it was stopped before, resume it as well.
- If the chip resets itself, the M33 can miss a breakpoint very early in its program.
- If the M33 starts at a wrong address, set `M33_VECTOR_TABLE` at the top of `ra8p1_dual.py` and run
  `new-dual-launch.ps1` again.
