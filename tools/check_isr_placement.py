#!/usr/bin/env python3
"""
check_isr_placement.py - prove the display scan-out interrupt path is cache-safe.

Why this exists
---------------
lib/sonos_scanout lets the two interrupts that keep the MIPI-DSI panel
refreshing (the DW-GDMA frame-done ISR and the DSI bridge ISR) run while a
flash write has the cache disabled. That is only safe if EVERY instruction they
execute and every byte they read is in internal RAM. One function left in flash,
or one string literal (the upstream bridge ISR logged with TAG "lcd.dsi", a
flash literal), and an underrun during an NVS save reads flash with the cache
off. Nothing at compile time says so and it would not show on the bench until
the two coincided, so the linked firmware is checked instead.

How it decides
--------------
It reads only the linked ELF, with the toolchain's own objdump:

 1. Section headers (objdump -h). Code sections whose address is in internal
    RAM (SOC_IRAM 0x4FF00000-0x4FFC0000, TCM, LP RAM) are disassembled; flash
    code is never needed, because reaching it is already the failure.
 2. Starting from the ISR roots below, it walks every direct call and jump
    (jal/j/branches carry their target in the encoding) and every auipc+jalr
    pair. Each target must be:
      - inside an internal-RAM code section (then it is walked in turn), or
      - in mask ROM (0x4FC00000-0x4FC20000), which needs no cache.
 3. RISC-V has no literal pools: a string or table address is built with
    lui/auipc and then addi or a load/store offset. The script tracks those
    register values itself, per function, in instruction order (any other
    write to the register, or a call for the caller-saved ones, forgets it).
    objdump's own "# addr <sym>" comments are NOT used: its tracking runs on
    across function boundaries and annotated a plain "lbu a5,0(a5)" in
    dw_gdma_channel_use_link_list as reading 0x40000000. Every address formed
    or dereferenced this way must not be in:
      - flash IROM/DROM  0x40000000-0x43FFFFFF  (SOC_IROM/DROM_LOW..HIGH)
      - PSRAM            0x48000000-0x4BFFFFFF  (SOC_EXTRAM_LOW..HIGH)
    The ranges are the same for esp32p4_es and esp32p4 (soc.h of both SDKs).
    A bare "lui a5,0x40000" followed by add/or is a constant, not an address
    (dw-gdma's non-cacheable alias offset is exactly that) and is not flagged.
 4. The diagnostic counters must be in internal RAM, the library's own symbol
    must be present (so it is this library's driver that was linked, not the
    SDK's), and every root must be in internal RAM.

Indirect calls through a register cannot be followed statically. They are
listed (-v), not failed. On this path they are (a) the DW-GDMA callbacks, of
which SonosESP registers only one and it is already a root
(mipi_dsi_dma_trans_done_cb), (b) the panel's on_refresh_done tail call, NULL
in SonosESP, and (c) esp_timer_get_time()'s systimer_hal.ticks_to_us, which
ESP-IDF itself keeps cache-safe under CONFIG_ESP_TIMER_IN_IRAM.
SonosESP registers no on_refresh_done / on_color_trans_done panel callback; if
one is ever added it must be IRAM_ATTR (the driver refuses it otherwise) and
should be added to ROOTS here.

What it cannot see: memory reached only through a pointer loaded at run time
(dpi_panel, the DMA channel, link lists). The driver checks those placements
itself at panel creation and falls back to the stock interrupt flags if any is
outside internal RAM; the boot log reports the result as control_internal=1.

Usage:
    python tools/check_isr_placement.py -e esp32_4inch
    python tools/check_isr_placement.py --elf .pio/build/esp32_7inch/firmware.elf
    python tools/check_isr_placement.py -e esp32_4inch -v     # print the call tree
Exit 0 = clean, 1 = a violation, 2 = could not run (missing ELF/objdump/root).
"""

import argparse
import os
import re
import shutil
import subprocess
import sys

# Interrupt entry points and the callback the DW-GDMA ISR calls through a
# pointer. Everything they reach is walked.
ROOTS = [
    'mipi_dsi_bridge_isr_handler',   # DSI bridge: underrun (and rev3 VSYNC)
    'dw_gdma_channel_default_isr',   # DW-GDMA: frame transfer done
    'mipi_dsi_dma_trans_done_cb',    # its on_full_trans_done: restarts the frame DMA
]

# Written from the ISRs above; must not be in flash or PSRAM.
COUNTERS = [
    's_scanout_frames', 's_scanout_last_us', 's_scanout_max_gap_us',
    's_scanout_window_gap_us', 's_scanout_underruns',
]

# Present only when lib/sonos_scanout's driver is the one linked.
LIBRARY_MARKERS = ['sonos_scanout_get_stats', 'sonos_scanout_dw_allow_iram_isr']

FLASH = (0x40000000, 0x44000000)
PSRAM = (0x48000000, 0x4C000000)
ROM = (0x4FC00000, 0x4FC20000)
INTERNAL_CODE = [
    (0x4FF00000, 0x4FFC0000),   # HP L2MEM (IRAM/DRAM)
    (0x30100000, 0x30102000),   # TCM
    (0x50108000, 0x50110000),   # LP RAM
]


def in_range(addr, rng):
    return rng[0] <= addr < rng[1]


def forbidden(addr):
    if in_range(addr, FLASH):
        return 'flash'
    if in_range(addr, PSRAM):
        return 'PSRAM'
    return None


def find_objdump(explicit):
    if explicit:
        return explicit
    env = os.environ.get('RISCV_OBJDUMP')
    if env:
        return env
    home = os.path.expanduser('~')
    for name in ('riscv32-esp-elf-objdump.exe', 'riscv32-esp-elf-objdump'):
        cand = os.path.join(home, '.platformio', 'packages', 'toolchain-riscv32-esp', 'bin', name)
        if os.path.isfile(cand):
            return cand
    return shutil.which('riscv32-esp-elf-objdump')


def run(objdump, args):
    return subprocess.run([objdump] + args, check=True, capture_output=True,
                          text=True, errors='replace').stdout


def read_sections(objdump, elf):
    """[(name, vma, size, is_code)] from objdump -h."""
    out = run(objdump, ['-h', elf])
    sections = []
    lines = out.splitlines()
    head = re.compile(r'^\s*\d+\s+(\S+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+')
    for i, line in enumerate(lines):
        m = head.match(line)
        if not m:
            continue
        flags = lines[i + 1] if i + 1 < len(lines) else ''
        sections.append((m.group(1), int(m.group(3), 16), int(m.group(2), 16), 'CODE' in flags))
    return sections


def read_symbols(objdump, elf):
    """name -> (addr, section) for every symbol (objdump -t)."""
    out = run(objdump, ['-t', elf])
    syms = {}
    # "4ff0a1b2 g     F .iram0.text	00000042 name"
    pat = re.compile(r'^([0-9a-fA-F]{8})\s.{7}\s(\S+)\s+([0-9a-fA-F]+)\s+(.+)$')
    for line in out.splitlines():
        m = pat.match(line)
        if m:
            name = m.group(4).strip()
            # keep the first definition; local duplicates (TAG etc.) are irrelevant here
            syms.setdefault(name, (int(m.group(1), 16), m.group(2)))
    return syms


def disassemble(objdump, elf, section_names):
    """{func_start: (name, [(addr, mnemonic, text)])} for the given sections."""
    args = ['-d', '--no-show-raw-insn']
    for s in section_names:
        args += ['-j', s]
    out = run(objdump, args + [elf])
    funcs = {}
    cur = None
    fhead = re.compile(r'^([0-9a-fA-F]{8}) <([^>]+)>:\s*$')
    insn = re.compile(r'^\s*([0-9a-fA-F]+):\s+(\S+)\s*(.*)$')
    for line in out.splitlines():
        m = fhead.match(line)
        if m:
            cur = int(m.group(1), 16)
            funcs[cur] = (m.group(2), [])
            continue
        if cur is None:
            continue
        m = insn.match(line)
        if m:
            funcs[cur][1].append((int(m.group(1), 16), m.group(2), m.group(3)))
    return funcs


ADDR_REF = re.compile(r'\b([0-9a-fA-F]{8})\s*<([^>]+)>')
STORES = {'sb', 'sh', 'sw', 'sd', 'fsh', 'fsw', 'fsd', 'c.sw', 'c.swsp', 'c.fsw', 'c.fsd'}
# "8(a5)", "-12(sp)", "(a5)" - offset and base register of a memory operand
MEM_OPERAND = re.compile(r'^(-?(?:0x)?[0-9a-fA-F]*)\((\w+)\)$')


CALLER_SAVED = {'ra', 't0', 't1', 't2', 't3', 't4', 't5', 't6',
                'a0', 'a1', 'a2', 'a3', 'a4', 'a5', 'a6', 'a7'}


def clobber(regs):
    """A call may change every caller-saved register; s0-s11 survive it."""
    for r in CALLER_SAVED:
        regs.pop(r, None)


def is_control(mnemonic):
    m = mnemonic.lower()
    return (m.startswith('j') or m.startswith('b') or m in ('call', 'tail')
            or m.startswith('c.j') or m.startswith('c.b') or m.startswith('esp.lp'))


def main():
    ap = argparse.ArgumentParser(description='Fail if the scan-out ISR path touches flash or PSRAM.')
    ap.add_argument('-e', '--env', help='PlatformIO env; reads .pio/build/<env>/firmware.elf')
    ap.add_argument('--elf', help='path to firmware.elf (overrides --env)')
    ap.add_argument('--objdump', help='riscv32-esp-elf-objdump (default: the PlatformIO toolchain)')
    ap.add_argument('-v', '--verbose', action='store_true', help='print every function reached')
    a = ap.parse_args()

    elf = a.elf or (os.path.join('.pio', 'build', a.env, 'firmware.elf') if a.env else None)
    if not elf or not os.path.isfile(elf):
        print(f'check_isr_placement: no ELF ({elf!r}); build first or pass --elf', file=sys.stderr)
        return 2
    objdump = find_objdump(a.objdump)
    if not objdump:
        print('check_isr_placement: riscv32-esp-elf-objdump not found (pass --objdump)', file=sys.stderr)
        return 2

    sections = read_sections(objdump, elf)
    code_secs = [s for s in sections if s[3] and s[2] > 0
                 and any(in_range(s[1], r) for r in INTERNAL_CODE)]
    if not code_secs:
        print('check_isr_placement: no internal-RAM code sections found', file=sys.stderr)
        return 2
    syms = read_symbols(objdump, elf)
    funcs = disassemble(objdump, elf, [s[0] for s in code_secs])
    starts = sorted(funcs)

    def internal_code(addr):
        return any(s[1] <= addr < s[1] + s[2] for s in code_secs)

    def func_at(addr):
        # the function whose disassembly block contains addr
        lo, hi = 0, len(starts) - 1
        best = None
        while lo <= hi:
            mid = (lo + hi) // 2
            if starts[mid] <= addr:
                best = starts[mid]
                lo = mid + 1
            else:
                hi = mid - 1
        return best

    errors = []
    notes = []

    for marker in LIBRARY_MARKERS:
        if marker not in syms:
            errors.append(f'{marker} missing: lib/sonos_scanout is not linked, so the SDK '
                          f'driver (cache-unsafe) is the one in this image')

    for name in COUNTERS:
        if name not in syms:
            errors.append(f'counter {name} not found in the symbol table')
            continue
        addr, sec = syms[name]
        where = forbidden(addr)
        if where:
            errors.append(f'counter {name} @0x{addr:08x} ({sec}) is in {where}')

    queue = []
    for root in ROOTS:
        if root not in syms:
            print(f'check_isr_placement: root {root} not in the ELF', file=sys.stderr)
            return 2
        addr, sec = syms[root]
        if not internal_code(addr):
            errors.append(f'root {root} @0x{addr:08x} is in {sec}, not internal RAM')
            continue
        queue.append((func_at(addr), root))

    def sym_near(addr):
        best = None
        for n, (sa, _sec) in syms.items():
            if sa <= addr and (best is None or sa > best[1]):
                best = (n, sa)
        return f'{best[0]}+0x{addr - best[1]:x}' if best and addr - best[1] < 0x10000 else '?'

    seen = {}
    while queue:
        start, via = queue.pop()
        if start is None or start in seen:
            continue
        name, body = funcs[start]
        seen[start] = via
        end = body[-1][0] + 4 if body else start
        regs = {}   # register -> address built by lui/auipc(+addi) in THIS function

        def code_target(addr, mnem, target, label=None):
            if start <= target < end:
                return  # branch inside the function
            label = f'{label or sym_near(target)} @0x{target:08x}'
            if internal_code(target):
                queue.append((func_at(target), name))
            elif in_range(target, ROM):
                notes.append(f'{name} -> ROM {label}')
            else:
                where = forbidden(target) or 'not internal RAM'
                errors.append(f'{name}+0x{addr - start:x}: {mnem} to {label} ({where})')

        def data_ref(addr, mnem, target):
            where = forbidden(target)
            if where:
                errors.append(f'{name}+0x{addr - start:x}: {mnem} uses {sym_near(target)} '
                              f'@0x{target:08x} ({where})')

        for addr, mnem, text in body:
            m = mnem.lower()
            ops = [o.strip() for o in text.split('#')[0].split(',')] if text else []
            # Direct jumps/branches carry their target in the encoding, and
            # objdump prints it as "<hex> <sym>".
            if is_control(m) and m not in ('jalr', 'jr', 'c.jalr', 'c.jr'):
                for t, s in ADDR_REF.findall(text.split('#')[0]):
                    code_target(addr, mnem, int(t, 16), s)
                if m in ('jal', 'call', 'c.jal'):
                    clobber(regs)
                continue
            if m in ('jalr', 'jr', 'c.jalr', 'c.jr'):
                # jalr [rd,] off(rs) | jalr rs | jr rs
                src = ops[-1] if ops else ''
                mm = MEM_OPERAND.match(src)
                base, off = (mm.group(2), int(mm.group(1) or '0', 0)) if mm else (src, 0)
                if base in regs:
                    code_target(addr, mnem, (regs[base] + off) & 0xFFFFFFFF)
                elif not (base == 'ra' and off == 0):   # "jr ra" is a return
                    notes.append(f'{name}+0x{addr - start:x}: indirect {mnem} {text.strip()} (not followed)')
                clobber(regs)
                continue
            if m == 'lui' and len(ops) == 2:
                regs[ops[0]] = (int(ops[1], 0) << 12) & 0xFFFFFFFF
                continue
            if m == 'auipc' and len(ops) == 2:
                imm = int(ops[1], 0)
                if imm & 0x80000:
                    imm -= 0x100000
                regs[ops[0]] = (addr + (imm << 12)) & 0xFFFFFFFF
                continue
            if m == 'addi' and len(ops) == 3 and ops[1] in regs:
                val = (regs[ops[1]] + int(ops[2], 0)) & 0xFFFFFFFF
                data_ref(addr, mnem, val)   # a pointer formed here (e.g. a string literal)
                regs[ops[0]] = val
                continue
            if m == 'mv' and len(ops) == 2:
                if ops[1] in regs:
                    regs[ops[0]] = regs[ops[1]]
                else:
                    regs.pop(ops[0], None)
                continue
            # Loads, stores and AMOs: "lw a0,8(a5)", "sw a4,0(a2)", "amoadd.w zero,a4,(a5)"
            mem = MEM_OPERAND.match(ops[-1]) if ops else None
            if mem and mem.group(2) in regs:
                data_ref(addr, mnem, (regs[mem.group(2)] + int(mem.group(1) or '0', 0)) & 0xFFFFFFFF)
            # Whatever this instruction writes (its first operand; stores write
            # memory, not a register) no longer holds a tracked address.
            if ops and m not in STORES:
                regs.pop(ops[0], None)

    print(f'check_isr_placement: {elf}')
    print(f'  {len(seen)} function(s) reached from {len(ROOTS)} root(s), all in internal RAM'
          if not errors else f'  {len(seen)} function(s) reached from {len(ROOTS)} root(s)')
    if a.verbose:
        for start in sorted(seen, key=lambda s: funcs[s][0]):
            print(f'    0x{start:08x} {funcs[start][0]}  (from {seen[start]})')
        for n in sorted(set(notes)):
            print(f'    note: {n}')
    else:
        indirect = sum(1 for n in set(notes) if 'indirect' in n)
        if indirect:
            print(f'  {indirect} indirect call(s) not followed (-v lists them)')
    if errors:
        print(f'  FAIL: {len(errors)} violation(s) - this code would read flash/PSRAM with the cache off:')
        for e in errors:
            print(f'    {e}')
        return 1
    print('  OK: no flash or PSRAM address on the scan-out interrupt path')
    return 0


if __name__ == '__main__':
    sys.exit(main())
