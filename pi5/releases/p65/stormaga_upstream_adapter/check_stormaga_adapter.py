from pathlib import Path
import subprocess
base=Path("/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5")
out=base/"stormaga_upstream_adapter"
core=base/"chipset122/core/src"
chip_sources=[str(f) for f in sorted(core.glob("*.c"))]
common=[str(out/"stormaga_pi5_bus.c"),str(out/"stormaga_pi5_usb_ingress.c"),
        str(base/"chipset119/bridge.c"),str(base/"chipset119/mouse.c"),
        *chip_sources]
flags=["-std=gnu11","-O2","-Wall","-Wextra",
       "-I"+str(base/"chipset122/core/include"),"-I"+str(out)]
for name in ("test_stormaga_pi5_bus","test_stormaga_pi5_usb_ring",
             "test_stormaga_pi5_usb_keyboard"):
 args=["cc",*flags,str(out/(name+".c")),*common,
       "-lm","-o",str(out/name)]
 subprocess.run(args,check=True)
 subprocess.run([str(out/name)],check=True)
compiler="/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-gcc"
for name in ("stormaga_pi5_bus","stormaga_pi5_usb_ingress"):
 subprocess.run([compiler,"-O2","-mbig-endian","-ffreestanding","-fno-builtin",
  "-I"+str(base/"chipset122/core/include"),"-I"+str(out),
  "-c",str(out/(name+".c")),"-o",str(out/(name+".a64be.o"))],check=True)
print("PASS: three full StormAGA tests and two AArch64 big-endian compilations")
