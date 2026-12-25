# CarsonOS Hybrid

<div align="center">

```text
   ┌──────────────────────────────┐
   │   ██████╗  █████╗ ██████╗    │
   │  ██╔════╝ ██╔══██╗██╔══██╗   │
   │  ██║      ███████║██████╔╝   │
   │  ██║      ██╔══██║██╔══██╗   │
   │  ██║      ██║  ██║██║  ██║   │
   │  ╚██████╗ ██║  ██║██║  ██║   │
   │   ╚═════╝ ╚═╝  ╚═╝╚═╝  ╚═╝   │
   │           HYBRID             │
   └──────────────────────────────┘
```

**CARSONOS HYBRID**  
*An experimental operating system built from the ground up.*

</div>


**CarsonOS Hybrid** is an experimental operating-system project exploring a hybrid design: an original kernel with a Linux-inspired userland and familiar developer tooling.

The initial target is **x86_64 PCs**, with development and testing focused on virtual machines before any physical-hardware experiments.

> **Project status:** Experimental beta development. The repository includes the CarsonWM desktop prototype, CarsonBrowse's text-first HTTP parser/request core, an E1000 driver prototype, CarsonNet packet-building/parsing foundations, and a native CarsonShell disk-inventory command. Live internet access, DHCP/IP configuration, HTTPS, Wi-Fi hardware support, and a complete browser UI are not implemented yet. CarsonShell includes initial `net status`, `net up`, `net help`, `disk list`, and `disk info` commands. Native disk formatting remains disabled until CarsonOS can safely select a separate data disk instead of risking the disk containing the running OS. CarsonDisk is also available as a host-side utility for preparing disposable VM image files.

## Project goals

- Develop an original x86_64 kernel.
- Boot through the Limine bootloader using the Limine boot protocol.
- Build kernel components primarily in C, with NASM assembly where low-level entry or CPU support requires it.
- Establish memory management, interrupt handling, basic drivers, and a system-call interface.
- Create a small userland with system services, libraries, shell, and command-line utilities.
- Work toward filesystem support, process management, and eventually a graphical desktop.
- Produce reproducible build scripts and a bootable ISO for virtual-machine testing.

## Design overview

The intended system is divided into layers:

1. **Boot:** Limine loads the kernel and supplies boot information.
2. **Kernel:** CPU setup, interrupts, memory management, drivers, and core scheduling/runtime facilities.
3. **System interface:** A defined system-call boundary between kernel and user programs.
4. **Userland:** CarsonOS services, libraries, shell, and command-line utilities.
5. **Desktop:** A future graphical environment and applications.

Linux and other open-source operating systems may inform design decisions, but CarsonOS Hybrid is not a Linux distribution or a Linux-kernel fork. Third-party components will retain their own licenses and notices.

## Planned technology

| Area | Initial choice |
| --- | --- |
| CPU architecture | x86_64 |
| Kernel languages | C and NASM |
| Bootloader / protocol | Limine |
| Build system | GNU Make |
| Kernel toolchain | x86_64-elf cross-compiler |
| Initial testing | QEMU |
| Additional testing | VirtualBox |
| Initial boot target | UEFI |
| Initial userland | Minimal custom userland |

These choices may evolve as the project develops.

## Repository layout

```text
CarsonOS-Hybrid/
├── boot/                 # Bootloader configuration and assets
├── kernel/
│   ├── arch/x86_64/      # Architecture-specific code
│   ├── drivers/          # Device drivers
│   ├── include/          # Kernel headers
│   └── mm/               # Memory management
├── userland/
│   ├── coreutils/        # Basic command-line utilities
│   ├── services/         # User-space services
│   └── shell/            # CarsonShell
├── tools/                # Host-side development utilities, including CarsonDisk
├── tests/                # Host-side utility tests
├── libraries/            # Shared user-space libraries
├── filesystem/           # Filesystem code and tools
├── desktop/              # Future graphical environment
├── apps/                 # Future applications
├── scripts/              # Build and development scripts
├── build/                # Generated build output
└── iso/                  # ISO staging/output
```

## CarsonDisk: virtual-disk image utility

CarsonDisk currently runs on the development host, not inside CarsonOS. It creates, inspects, and quick-formats **regular virtual-disk image files** as FAT32 superfloppy volumes. The image can then be attached to a VM as a secondary virtual disk.

Create a new 2 GiB image:

```sh
python3 tools/carsondisk.py create --image vm-data.img --size-mib 2048
```

Inspect an image:

```sh
python3 tools/carsondisk.py info --image vm-data.img
```

Quick-format an existing image:

```sh
python3 tools/carsondisk.py format --image vm-data.img
```

Formatting requires typing the exact confirmation phrase shown by the tool. The utility refuses symbolic links and non-regular files, including raw block-device paths. `create` never overwrites an existing file. This is a quick format: it replaces filesystem metadata but does not securely erase old file-data sectors. The current formatter creates a FAT32 volume across the entire image; it does not create a partition table or format physical disks.

Run the host-side tests with:

```sh
make carsondisk-check
```

## Development environment

The intended development environment is Linux (a native Linux installation or WSL2), with Windows-hosted virtual machines used for testing if desired.

Typical tools include:

- GCC and binutils, including an `x86_64-elf` cross-toolchain
- NASM
- GNU Make
- Git
- Limine
- xorriso and mtools
- QEMU and GDB

The kernel ELF can be built with `make` using an x86_64 GCC toolchain and NASM. The GitHub Actions workflow builds a BIOS/UEFI hybrid ISO on pushes, pull requests, and manual runs, then uploads it as an artifact. Run `make clean` to remove generated objects and the ELF. The workflow uses Limine's binary release for boot support.

## Current roadmap

- [ ] Establish the cross-compilation toolchain and build system
- [ ] Add Limine configuration and kernel entry point
- [ ] Boot a minimal kernel in QEMU
- [ ] Print kernel diagnostics and inspect boot information
- [ ] Add GDT/IDT and interrupt handling
- [ ] Implement physical and virtual memory management
- [x] Add initial E1000 driver and CarsonNet packet foundations (hardware integration still pending)
- [x] Add CarsonBrowse beta HTTP parser/request core (live transport pending)
- [ ] Add basic drivers and a kernel debugging interface
- [ ] Define the system-call ABI
- [ ] Start CarsonShell and basic userland utilities
- [ ] Add filesystem and process support
- [x] Add native, offline disk inventory (`disk list` / `disk info`) to CarsonShell
- [ ] Add safe secondary-disk selection and native FAT32 formatting
- [x] Add native CarsonWM System Settings with runtime Default, Custom (original teal), and Christmas themes
- [ ] Explore a graphical desktop
- [ ] Produce documented bootable ISO releases

## Safety and testing

CarsonOS Hybrid is experimental software. Test early builds in an isolated virtual machine with disposable virtual disks. Do not use experimental images on a primary computer or on disks containing important data.

No physical-disk installation procedure is provided at this stage. CarsonDisk is intentionally limited to regular image files and should be used with disposable VM images.

## Contributing

Issues, design discussions, and focused pull requests are welcome. Please describe the change, its rationale, and how it was tested. Keep generated build artifacts out of source commits unless a release explicitly requires them.

## License

The original project files in this repository are licensed under the MIT License; see [LICENSE](LICENSE).

Third-party code, tools, bootloader components, and assets remain subject to their respective licenses. Their required notices must be preserved.


## Native CarsonOS disk commands

CarsonShell includes a kernel-built, offline disk inventory command:

- `disk list` — reports the detected ATA primary-master disk and valid MBR partition entries.
- `disk info` — reports the detected disk's sector count and sector size.
- `disk format` — currently refuses to format anything.

The native command is compiled from `kernel/drivers/storage/disk.c` and linked into the kernel through the root Makefile. It requires no guest-side Python installation or network connection.

**Formatting is intentionally disabled for now.** The current ATA driver exposes only the primary-master device, which may contain the running OS. Formatting must wait until the storage layer can identify and safely target a separate virtual disk or partition. The inventory commands are read-only and do not modify disk sectors.
