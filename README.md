# TI-99/Sim

A Texas Instruments TI-99/4A home computer emulator.

## About This Repository

**This is not my project.** TI-99/Sim was created by Marc Rousseau. The original source and documentation can be found at:

- https://www.mrousseau.org/programs/ti99sim/

I have placed it on GitHub to make small modifications for my own use and to potentially include it as a submodule in other projects.

For full documentation, see [doc/README.html](doc/README.html).

## Building with CMake

```bash
mkdir build
cd build
cmake ..
make
```

## Building with Make (Original)

See [doc/README.html](doc/README.html) for the original build instructions using the provided Makefiles.

## Harness Mode

`ti99sim-console` now supports a simple stdin/stdout harness protocol:

```bash
build-codex/bin/ti99sim-console --harness
```

For scripted use, there is a thin helper:

```bash
scripts/harness_client.py build-codex/bin/ti99sim-console "regs" "step 10" "peek_cpu 0x8300 16" "exit"
```

Or feed commands from stdin:

```bash
printf 'help\nregs\nexit\n' | scripts/harness_client.py build-codex/bin/ti99sim-console
```
