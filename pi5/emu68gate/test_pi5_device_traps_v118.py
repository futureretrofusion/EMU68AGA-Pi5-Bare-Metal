from pathlib import Path
p=Path(__file__).resolve().parent
s=(p/'be_payload_v118.c').read_text()
a=(p/'dev_sdlog/be_start_v118_sync_reads.S').read_text()
m=(p/'pi5_aga_sync_mmio_v118.c').read_text()
assert '0x018u,0x01au,0x01cu' not in s
assert '0x018u,0x01cu,0x01eu' in s
assert 'l3_io[L3_IDX(UINT64_C(0xdff000))]=0u;' in s
for cia in ('0xbfd000','0xbfe000','0xbfa000'):
 assert f'l3_be[rpseg][L3_IDX(UINT64_C({cia}))]=0u;' in s
assert 'pi5_custom_emulate_read_v118' in a
assert a.index('bl pi5_custom_emulate_read_v118')<a.index('bl pi5_custom_emulate_v89')
assert 'pi5_live_cia_read_v118' in s
assert 'pi5_cia_timers_v118_read' in s
assert '(esr&63u)!=7u' in m
assert 'pi5_aga119_custom_read(pi5_v118_live_aga_bridge()' in m
assert 'pi5_v118_dskbytr_reads++' in m
print('PASS: v118 Pi5 live custom/CIA LDR exceptions + original donor read-to-clear; no background DSKBYTR sampling')
