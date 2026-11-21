from pathlib import Path
p=Path(__file__).resolve().parent
source=(p/'M68k_Translator_pi5_v117.c').read_text()
native=(p/'ExecutionLoop_pi5_v117.c').read_text()
bridge=(p/'le_be_kick_bridge_v117.S').read_text()
fatal=(p/'dev_sdlog/be_start_v117_fault_stage.S').read_text()
le=(p/'le_main_v117.c').read_text()
assert source.count('pi5_v117_stage=')>=10
assert native.count('pi5_v117_stage=')==8
assert native.count('ARMCode();')==4
assert '    .skip 256' in bridge
for reg,offset in [(24,128),(25,136),(26,144),(27,152),(28,160)]:
 assert f'str x{reg},[x12,#{offset}]' in bridge
for name in ['stage','guest_pc','writer','block']:
 assert f'pi5_v117_{name}' in fatal
assert 'mrs x28,spsr_el1' in fatal
for i in range(16,21):assert f'pi5_be_fault_regs_v100[{i}]' in le
assert '0x7ff0000000000000' not in source.lower()
print('PASS: v117 Pi5 fault path captures translator/dispatch stage, guest PC, writer VA, block and SPSR in independent GPR carrier')
