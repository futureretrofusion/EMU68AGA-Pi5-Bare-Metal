from pathlib import Path
import subprocess as sp,shutil,hashlib
h=Path.home();q=h/'Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5'
p=q/'emu68_p68_fullscreen_cursor_jit_probe_from_p67'
a=q/'stormaga_upstream_adapter'; old=h/'Downloads/EMU68AGA_PI5_P53_PAULA_IRQ_TRACE_20261213/libstormaga_emu68_pi5.a'
d=p/'p68_adapter';d.mkdir(exist_ok=False)
original=sp.check_output(['aarch64-linux-gnu-ar','p',str(old),'02_bridge.o'])
assert original==(a/'build_a64be/02_bridge.o').read_bytes()
s=(q/'chipset119/bridge.c').read_text()
assert s.count('    default: return 0xffffu;')==1
# This callback is reached only after the actual disk core declines access.
# Pi4 virtual backend: no disk, pot counter or unsupported external device returns zero.
s=s.replace('    default: return 0xffffu;','''    case DSKDATR: case DSKBYTR:
    case POT0DAT: case POT1DAT: return 0u;
    default: return 0xffffu;''')
(d/'bridge.c').write_text(s)
tool=h/'toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-gcc'
flags=['-O2','-std=gnu11','-mbig-endian','-march=armv8-a+crc','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-fno-pie','-mstrict-align','-DAGA_PISTORM=1','-mno-outline-atomics','-I'+str(q/'chipset122/core/include'),'-I'+str(q/'chipset122/core/src'),'-I'+str(a),'-I'+str(q/'chipset119')]
sp.run([str(tool),*flags,'-c',str(d/'bridge.c'),'-o',str(d/'02_bridge.o')],check=True)
lib=d/'libstormaga_emu68_pi5.a';shutil.copy2(old,lib)
sp.run(['aarch64-linux-gnu-ar','r',str(lib),str(d/'02_bridge.o')],check=True)
for member in sp.check_output(['aarch64-linux-gnu-ar','t',str(old)]).decode().splitlines():
 o=sp.check_output(['aarch64-linux-gnu-ar','p',str(old),member])
 n=sp.check_output(['aarch64-linux-gnu-ar','p',str(lib),member])
 assert (o!=n)==(member=='02_bridge.o'),member
f=p/'CMakeLists.txt';s=f.read_text()
a='target_link_libraries(Emu68.elf "'+str(old)+'")'
assert s.count(a)==1
f.write_text(s.replace(a,'target_link_libraries(Emu68.elf "'+str(lib)+'")'))
print('Archive parity audit PASS: only 02_bridge.o changed, all original P53 members preserved.')
