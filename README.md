# PVS-14 rev2 Power / Control Board

Replacement power & control PCB and CH32V003 firmware for [OpenPVS14](https://github.com/chanmin723/OpenPVS14).

![PCB front](hardware/pvs14_pcb_rev2_f.png)
![PCB back](hardware/pvs14_pcb_rev2_b.png)
![Assembled PCB in housing](docs/assembled_pcb_in_housing.jpg)

## Hardware

- **Power:** 1x AA only (alkaline or NiMH, **no 14500 / Li-ion**, no reverse polarity protection, unless you use the OpenPVS14 coin pcb for the battery cap). `TPS61299` boost (~3.17 V `VREG`), `TPS22919` load switch for tube.
- **MCU:** `CH32V003F4U6` (SWIO header `J7`: `VREG / GND / SWIO`).
- **IR & light sense:** 850 nm IR LED (`Q1` / `AO3400A`) + `PD204-6C` photodiode (`MCP6001` buffer).
- **Files (`hardware/`):**
  - `pvs14_pcb_rev2.{kicad_pro,kicad_sch,kicad_pcb,pdf,step}`: main board & schematic
  - `rs1010_module/`: sub-board for the RS1010 2P3T mode switch (I ended up not using it)
  - `production/`: gerbers, BOM, positions, netlist (for both boards)
  - `bom/ibom.html`: interactive BOM
  - `3d/`:
    - `pvs-ir_block.step`: 3D-printed baffle separating the IR LED and `PD204-6C` photodiode so the IR emitter doesn't leak into the light sensor (print in opaque filament)
    - `openpvs_mod-upper.step` / `openpvs_mod-psu.step`: modded OpenPVS14 upper and lower/PSU housings:
      - 2 IR windows (IR LED + photodiode)
      - removed gain hole (for tubes without manual gain)
      - deeper hole for a `1/4-20x6x8` heat-set insert
      - `psu`: modified to take a bent strip for the battery `+` contact instead of a brass tube

Jumpers on the back (`JP2`-`JP4`) configure manual gain wiring.. labels are silkscreened on the PCB.

## Firmware

Uses [`ch32fun`](https://github.com/cnlohr/ch32fun) as a submodule. All app code is in `firmware/main.c`, app settings in `firmware/config.h`, and `ch32fun` options in `firmware/funconfig.h`.

### Build & Flash

Requires a RISC-V toolchain (`riscv-none-elf-gcc` / `ch32fun` prereqs) and `minichlink`.

```sh
git submodule update --init   # if not cloned with --recursive
cd firmware
make
make flash
```

Debug telemetry over SWIO (`printf` compiles out when `LOG=0`):

```sh
make -B LOG=1 flash
minichlink -T
```

### Defaults (`firmware/config.h`)

- **Battery (1× AA, `CFG_VREG_MV = 3168`):** warn `< 1100 mV` (clears `>= 1180 mV`), cutoff `< 900 mV` for `1 s` (latched until power cycle).
- **Light cutoff (`PD204-6C`, ideally, recalibrate in housing):**
  - Moderate: raw `>= 35` for `20 s`
  - Extreme: raw `>= 200` for `500 ms`
  - Auto-recovers after raw `<= 15` for `1 s` (disarms IR until switch is cycled)
- **Status LED (`PC4` / `TIM1_CH4`):** 5 kHz PWM, 50% duty
  - Steady = IR on
  - Single blink (every 2 s) = low battery
  - Double blink (every 1 s) = fault (ADC, battery cutoff, or light trip)
- **Optional inputs (disabled by default):** `CFG_STOW_ENABLED`, `CFG_BUTTON_IR`.

`docs/` has the `PD204-6C` datasheet and scope captures (`VFUSED`, `VREG`, `BOOST_EN`).
