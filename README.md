# split-flap-emulator

An emulator for the [split-flap](https://github.com/DrewFerg11/split-flap) display hardware, so firmware changes
can be tested before they reach real boards.

The emulator runs the real controller and module firmware against emulated hardware. It does not re-implement
the firmware's logic. A model of the physical system (motor, encoder, flap drum, hall sensor, motor-current sense,
and the RS-485 bus between the controller and the modules) stands in for the electronics and mechanics, and
tests drive the display the way a user or host application does, then check what the virtual drums show.

## Status

Early. The repository has just been created and there is no usable emulator yet.

## Planned design

Two modes share one physical model, one bus model and one scenario format:

- **Native:** the firmware source is compiled for the PC against hardware shims. It is fast and covers a full wall
  of modules.
- **QEMU:** released firmware binaries run unchanged on an emulated CPU, with the bus model attached to their UART
  and pins. It is slower and covers a few modules, and serves as a release gate.

The command-line tool is `sfemu`.

## Not in scope

Emulating the PCBs electrically, the hardware CAD, and the display applications.

## License

GPL-2.0-only. See [LICENSE](LICENSE).
