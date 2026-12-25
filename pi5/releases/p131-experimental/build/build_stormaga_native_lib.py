from pathlib import Path
import subprocess
base=Path("/home/user/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5")
adapter=base/"stormaga_upstream_adapter"
build=adapter/"build_a64be"
build.mkdir(exist_ok=True)
tool=Path("/home/user/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin")
cc=str(tool/"aarch64_be-none-linux-gnu-gcc")
ar=str(tool/"aarch64_be-none-linux-gnu-ar")
nm=str(tool/"aarch64_be-none-linux-gnu-nm")
flags=["-O2","-std=gnu11","-mbig-endian","-march=armv8-a+crc",
 "-ffreestanding","-fno-builtin","-fno-stack-protector",
 "-fno-pic","-fno-pie","-mstrict-align",
 "-I"+str(base/"chipset122/core/include"),
 "-I"+str(base/"chipset122/core/src"),"-I"+str(adapter)]
sources=[
 adapter/"stormaga_pi5_bus.c",
 adapter/"stormaga_pi5_usb_ingress.c",
 base/"chipset119/bridge.c",
 base/"chipset119/mouse.c",
 *sorted((base/"chipset122/core/src").glob("*.c")),
]
objects=[]
for k,src in enumerate(sources):
 obj=build/(f"{k:02d}_"+src.stem+".o")
 subprocess.run([cc,*flags,"-c",str(src),"-o",str(obj)],check=True)
 objects.append(obj)
lib=adapter/"libstormaga_emu68_pi5.a"
if lib.exists():lib.unlink()
subprocess.run([ar,"rcs",str(lib),*[str(o) for o in objects]],check=True)
r=subprocess.run([nm,"-g","--defined-only",str(lib)],check=True,
 capture_output=True,text=True)
for sym in ("frf_stormaga_pi5_init","frf_stormaga_pi5_usb_drain",
            "frf_stormaga_pi5_usb_drain_keys","aga_create",
            "aga_read","aga_write"):
 assert sym in r.stdout, f"missing {sym}"
 print("LINKABLE",sym)
print("PASS: real unmodified StormAGA core and adapters bundled as native AArch64 BE static library",
      lib,lib.stat().st_size,"bytes",len(objects),"objects")
