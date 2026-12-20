# Wyvern BIOS

The PlayStation 2 BIOS that ships with Wyvern. It contains no Sony code. Wyvern
uses it when you haven't added a BIOS dumped from your own console; a dump in
Wyvern's `bios` folder always takes priority.

It has a boot screen, the EE and IOP kernels and the services games need to start
from a PS2 disc. It has no system menu, memory card browser or clock settings, and
it doesn't play PS1 discs, audio CDs or DVD video.

**For Wyvern only.** Don't flash it to a real PS2: it doesn't set up the console's
memory controller and other hardware, so a real console won't boot from it.

## Building

Needs Clang with the MIPS backend, `ld.lld`, `llvm-objcopy`, GNU Make and Python 3.10
or newer. No PS2 SDK is needed. Wyvern's release build uses LLVM 23; older versions
may produce an IOP kernel that no longer fits its reserved memory.

```sh
make
```

The result is `build/WyvernBIOS.bin`, a 4 MiB ROM image. The release build copies it to
`resources/bios/wyvern-bios.bin` in Wyvern's package.

## Where it comes from

Wyvern BIOS is built from OpenPS2BIOS by Tamariba Devs, under the MIT licence; see
`LICENSE`, which must stay with this code. `UPSTREAM.txt` records the version it was
taken from and what Wyvern changed.

OpenPS2BIOS's authors describe how it was written: from public hardware documentation,
PS2SDK and PCSX2 used as references, and tests against a retail BIOS, without copying
their code and without Sony firmware, leaked SDKs or disassembly. They note it is not
strictly clean-room, because no separate team wrote a specification first. Changes made
for Wyvern follow the same rules.
