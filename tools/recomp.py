#!/usr/bin/env python3
"""
6502 static recompiler for NES MMC1 / MMC3 games (the Double Dragon collection; first written
for Contra Force (USA)).

Translates the game's 6502 code into C. Code is traced from the interrupt vectors, from the
switchable-bank candidates listed in config/banks.txt and from entry points the game logged
while running (entries_found.txt). Every block is keyed by (8 KB PRG bank, address): the
runtime looks up the bank currently mapped at the address, so bank switching just works.
Anything not recompiled runs on the interpreter, which is generated here from the very same
instruction templates, so both paths behave identically.

Several games go into one program: --prefix names each game's symbols (dd1_recomp_table, ...)
and files (gen/dd1_gen_*.c, gen/dd1_table.c). The interpreter (gen/interp.c) is shared.

usage: recomp.py ROM OUTDIR --prefix P [--entries FILE ...] [--save-entries FILE] [--banks FILE]
"""
import argparse, hashlib, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ops6502 import OPS, MODE_LEN, dis  # noqa: E402

MAX_INSNS = 96
FIXED_C000, FIXED_E000 = -2, -1  # bank placeholders resolved from the ROM size


# ------------------------------------------------------------------ instruction templates
class Ctx:
    """Operand / address strings for one instruction. Recompiled code passes constants,
    the interpreter passes runtime variables (o8, o16, pc0, npc)."""

    def __init__(self, o8, o16, pc, npc, const):
        self.o8, self.o16, self.pc, self.npc, self.const = o8, o16, pc, npc, const


def hexs(v, w=4):
    return '0x%0*X' % (w, v)


def addr_of(mode, c, lines):
    """emit address computation; returns (kind, expr) where kind is zp / abs"""
    if mode == 'zp':
        return 'zp', c.o8
    if mode == 'zpx':
        return 'zp', '(uint8_t)(%s + C.x)' % c.o8
    if mode == 'zpy':
        return 'zp', '(uint8_t)(%s + C.y)' % c.o8
    if mode == 'abs':
        return 'abs', c.o16
    if mode in ('abx', 'aby'):
        r = 'C.x' if mode == 'abx' else 'C.y'
        return 'abs', '(uint16_t)(%s + %s)' % (c.o16, r)
    if mode == 'izx':
        lines.append('{ uint8_t p_ = (uint8_t)(%s + C.x); ea = (uint16_t)(g_ram[p_] | g_ram[(uint8_t)(p_ + 1)] << 8); }' % c.o8)
        return 'abs', 'ea'
    if mode == 'izy':
        lines.append('ea = (uint16_t)((g_ram[%s] | g_ram[(uint8_t)(%s + 1)] << 8) + C.y);' % (c.o8, c.o8))
        return 'abs', 'ea'
    raise ValueError(mode)


def page_cross(mode, c):
    if mode == 'abx':
        return '((%s & 0xFF) + C.x > 0xFF)' % c.o16
    if mode == 'aby':
        return '((%s & 0xFF) + C.y > 0xFF)' % c.o16
    if mode == 'izy':
        return '((g_ram[%s] + C.y) > 0xFF)' % c.o8
    return '0'


def rd(kind, a, c):
    if kind == 'zp':
        return 'g_ram[%s]' % a
    if c.const and a.startswith('0x'):
        v = int(a, 16)
        if v < 0x2000:
            return 'g_ram[%s]' % hexs(v & 0x7ff)
        if 0x6000 <= v < 0x8000:
            return 'g_prgram[%s]' % hexs(v & 0x1fff)
        if v < 0x6000:
            return 'io_read(%s)' % a
    return 'RD(%s)' % a


def wr(kind, a, val, c):
    if kind == 'zp':
        return 'g_ram[%s] = %s;' % (a, val)
    if c.const and a.startswith('0x'):
        v = int(a, 16)
        if v < 0x2000:
            return 'g_ram[%s] = %s;' % (hexs(v & 0x7ff), val)
        if 0x6000 <= v < 0x8000:
            return 'g_prgram[%s] = %s;' % (hexs(v & 0x1fff), val)
        if v < 0x6000 or v >= 0x8000:
            return 'io_write(%s, %s);' % (a, val)
    return 'WR(%s, %s);' % (a, val)


BRANCH = {'BPL': '!C.n', 'BMI': 'C.n', 'BVC': '!C.v', 'BVS': 'C.v',
          'BCC': '!C.c', 'BCS': 'C.c', 'BNE': '!C.z', 'BEQ': 'C.z'}
LOADS = {'LDA': 'a', 'LDX': 'x', 'LDY': 'y'}
STORES = {'STA': 'C.a', 'STX': 'C.x', 'STY': 'C.y'}
ALU = {'ORA': 'C.a |= {m}; ZN(C.a);', 'AND': 'C.a &= {m}; ZN(C.a);', 'EOR': 'C.a ^= {m}; ZN(C.a);',
       'ADC': 'ADC({m});', 'SBC': 'ADC((uint8_t)~{m});', 'CMP': 'CMP(C.a, {m});',
       'CPX': 'CMP(C.x, {m});', 'CPY': 'CMP(C.y, {m});', 'BIT': 'BIT({m});'}
RMW = {'ASL': 'ASL', 'LSR': 'LSR', 'ROL': 'ROL', 'ROR': 'ROR', 'INC': 'INC', 'DEC': 'DEC'}
IMPLIED = {
    'CLC': 'C.c = 0;', 'SEC': 'C.c = 1;', 'CLI': 'C.i = 0;', 'SEI': 'C.i = 1;', 'CLV': 'C.v = 0;',
    'CLD': 'C.d = 0;', 'SED': 'C.d = 1;', 'NOP': '',
    'TAX': 'C.x = C.a; ZN(C.x);', 'TAY': 'C.y = C.a; ZN(C.y);', 'TXA': 'C.a = C.x; ZN(C.a);',
    'TYA': 'C.a = C.y; ZN(C.a);', 'TSX': 'C.x = C.s; ZN(C.x);', 'TXS': 'C.s = C.x;',
    'INX': 'C.x++; ZN(C.x);', 'INY': 'C.y++; ZN(C.y);', 'DEX': 'C.x--; ZN(C.x);', 'DEY': 'C.y--; ZN(C.y);',
    'PHA': 'PUSH(C.a);', 'PHP': 'PUSH(GETP() | 0x30);', 'PLA': 'C.a = PULL(); ZN(C.a);', 'PLP': 'SETP(PULL());',
}


def emit(op, c):
    """C statements for one instruction. Returns (lines, kind) where kind is
    'seq' (falls through), 'branch' (conditional, falls through), 'end' (ends the block),
    'endw' (falls through, but the block should end after it: mapper write / CLI / PLP)."""
    mn, mode, cyc, pen = OPS[op]
    L = ['CYC(%d);' % cyc]
    kind = 'seq'
    if mn in BRANCH:
        tgt = c.o16  # caller passes the resolved branch target in o16
        cross = ('%d' % (1 if (int(tgt, 16) ^ int(c.npc, 16)) & 0xff00 else 0)) if c.const else \
            '((%s ^ %s) & 0xFF00 ? 1 : 0)' % (tgt, c.npc)
        L.append('if (%s) { CYC(1 + %s); C.pc = %s; return; }' % (BRANCH[mn], cross, tgt))
        return L, 'branch'
    if mn == 'JMP':
        if mode == 'abs':
            L.append('C.pc = %s; return;' % c.o16)
        else:
            L.append('C.pc = (uint16_t)(RD(%s) | RD((uint16_t)((%s & 0xFF00) | ((%s + 1) & 0xFF))) << 8); return;'
                     % (c.o16, c.o16, c.o16))
        return L, 'end'
    if mn == 'JSR':
        ret = '(uint16_t)(%s + 2)' % c.pc if not c.const else hexs((int(c.pc, 16) + 2) & 0xffff)
        L.append('PUSH((uint8_t)(%s >> 8)); PUSH((uint8_t)%s); C.pc = %s; return;' % (ret, ret, c.o16))
        return L, 'end'
    if mn == 'RTS':
        L.append('{ uint8_t l_ = PULL(); C.pc = (uint16_t)((l_ | PULL() << 8) + 1); } return;')
        return L, 'end'
    if mn == 'RTI':
        L.append('SETP(PULL()); { uint8_t l_ = PULL(); C.pc = (uint16_t)(l_ | PULL() << 8); } return;')
        return L, 'end'
    if mn == 'BRK':
        ret = '(uint16_t)(%s + 2)' % c.pc if not c.const else hexs((int(c.pc, 16) + 2) & 0xffff)
        L.append('PUSH((uint8_t)(%s >> 8)); PUSH((uint8_t)%s); PUSH(GETP() | 0x30); C.i = 1; '
                 'C.pc = (uint16_t)(RD(0xFFFE) | RD(0xFFFF) << 8); return;' % (ret, ret))
        return L, 'end'
    if mn in IMPLIED and mode == 'imp':
        L.append(IMPLIED[mn])
        if mn in ('CLI', 'PLP'):
            kind = 'endw'
        return L, kind
    if mode == 'acc':
        L.append('C.a = %s8(C.a);' % RMW[mn])
        return L, kind
    if mode == 'imm':
        m = c.o8
        if mn in LOADS:
            r = LOADS[mn]
            L.append('C.%s = %s; ZN(C.%s);' % (r, m, r))
        elif mn in ALU:
            L.append(ALU[mn].format(m=m))
        # NOP #imm: nothing
        return L, kind
    # memory operand
    pre = []
    k, a = addr_of(mode, c, pre)
    L += pre
    if mn in LOADS or mn in ALU or mn == 'NOP':
        if pen:
            L.append('CYC(%s);' % page_cross(mode, c))
        if mn == 'NOP':
            return L, kind
        m = rd(k, a, c)
        if mn in LOADS:
            r = LOADS[mn]
            L.append('C.%s = %s; ZN(C.%s);' % (r, m, r))
        else:
            L.append(ALU[mn].format(m=m))
        return L, kind
    if mn in STORES:
        L.append(wr(k, a, STORES[mn], c))
        if k == 'abs' and (not (c.const and a.startswith('0x')) or int(a, 16) >= 0x8000):
            # mapper registers live at $8000-$FFFF: the code mapping may change
            if c.const and a.startswith('0x'):
                kind = 'endw'
            else:
                kind = 'maybe_mapper'
        return L, kind
    if mn in RMW:
        if k == 'abs' and not (c.const and a.startswith('0x')):
            if a != 'ea':
                L.append('ea = %s;' % a)
            a = 'ea'
        cst = c.const and a.startswith('0x')
        if k == 'abs' and not (cst and (int(a, 16) < 0x2000 or 0x6000 <= int(a, 16) < 0x8000)):
            # read-modify-write: the CPU writes the unchanged value first, then the result (the
            # MMC1 takes the first and ignores the second, which lands on the very next cycle)
            L.append('{ uint8_t o_ = %s; %s uint8_t t_ = %s8(o_); %s }' % (rd(k, a, c), wr(k, a, 'o_', c), RMW[mn], wr(k, a, 't_', c)))
            if not cst or int(a, 16) >= 0x8000:
                kind = 'endw' if cst else 'maybe_mapper'
        else:
            L.append('{ uint8_t t_ = %s8(%s); %s }' % (RMW[mn], rd(k, a, c), wr(k, a, 't_', c)))
        return L, kind
    raise ValueError('unhandled %02X %s %s' % (op, mn, mode))


# ------------------------------------------------------------------ ROM / tracing
class Rom:
    def __init__(self, data):
        if data[:4] != b'NES\x1a':
            sys.exit('not an iNES ROM')
        self.prg_banks16 = data[4]
        trainer = 512 if data[6] & 4 else 0
        self.prg = data[16 + trainer:16 + trainer + self.prg_banks16 * 0x4000]
        self.nbanks = len(self.prg) // 0x2000
        self.mapper = (data[6] >> 4) | (data[7] & 0xf0)
        self.sha1 = hashlib.sha1(data).hexdigest()

    def fixbank(self, b):
        if b == FIXED_C000:
            return self.nbanks - 2
        if b == FIXED_E000:
            return self.nbanks - 1
        return b

    def get(self, bank, pc):
        return self.prg[bank * 0x2000 + (pc & 0x1fff)]


def window_bank(pc, cur_bank, cur_window, rom):
    """bank mapped at pc when running code from (cur_bank, cur_window); None if unknown.
    MMC3: PRG mode 0 ($C000 and $E000 fixed). MMC1: mode 3 ($C000-$FFFF fixed to the last 16 KB,
    $8000-$BFFF one switchable 16 KB bank = two 8 KB banks that always go together)."""
    w = (pc >> 13) & 3
    if pc < 0x8000:
        return None
    if w == 3:
        return rom.nbanks - 1
    if w == 2:
        return rom.nbanks - 2
    if w == cur_window:
        return cur_bank
    if rom.mapper == 1 and cur_window in (0, 1):
        return (cur_bank & ~1) | w
    return None


class Block:
    def __init__(self, bank, pc):
        self.bank, self.pc = bank, pc
        self.insns = []  # (pc, op, operand, len)
        self.succ = []   # (bank, pc) known successors
        self.calls = []  # (window, pc) unknown-bank targets


def trace_block(rom, bank, pc):
    b = Block(bank, pc)
    win = (pc >> 13) & 3
    get = lambda a: rom.get(bank, a)
    p = pc
    while len(b.insns) < MAX_INSNS:
        if (p >> 13) & 3 != win or p < 0x8000:
            add_target(rom, b, p, bank, win)
            break
        op = get(p)
        if op not in OPS:
            break  # unknown opcode: the interpreter takes over here
        mn, mode, _, _ = OPS[op]
        n = MODE_LEN[mode]
        if ((p + n) >> 13) & 3 != win or p + n > 0xffff:
            break  # instruction straddles the window: leave it to the interpreter
        v = get(p + 1) if n == 1 else (get(p + 1) | get(p + 2) << 8 if n == 2 else 0)
        b.insns.append((p, op, v, 1 + n))
        nxt = (p + 1 + n) & 0xffff
        if mn in BRANCH:
            t = (nxt + (v - 256 if v >= 128 else v)) & 0xffff
            add_target(rom, b, t, bank, win)
        elif mn in ('JMP', 'JSR') and mode == 'abs':
            add_target(rom, b, v, bank, win)
            if mn == 'JSR':
                add_target(rom, b, nxt, bank, win)
            break
        elif mn in ('JMP', 'RTS', 'RTI', 'BRK'):
            break
        _, kind = emit(op, Ctx(hexs(v, 2), hexs(v), hexs(p), hexs(nxt), True)) if mn not in BRANCH else (None, 'branch')
        if kind == 'endw':
            add_target(rom, b, nxt, bank, win)
            break
        p = nxt
    else:
        add_target(rom, b, p, bank, win)
    return b


def bank_for(rom, pc, bank, win):
    return window_bank(pc, bank, win, rom)


def add_target(rom, b, t, bank, win):
    if t < 0x8000:
        return
    tb = window_bank(t, bank, win, rom)
    if tb is None:
        b.calls.append(((t >> 13) & 3, t))
    else:
        b.succ.append((tb, t))


# ------------------------------------------------------------------ code generation
# game hooks: prefix -> {(bank, pc): C call made before that instruction runs}. The shared
# interpreter checks the running game (g_curGame) and the bank mapped there before calling.
HOOKS = {
    # Double Dragon: the mode menu (A/B, 1/2 players) only moves on Select; let Up/Down move it too
    # A ('jump', call) hook returns a new PC (>= 0) to continue at instead, or -1 to run the code.
    'dd1': {
        (15, 0xE2C9): 'dd1_mode_menu_hook()',
        # 16:9 extended view (dd1_wide.c): sprites past the screen edge go to the side areas, and
        # the player may walk into them while the screen is locked
        (15, 0xFAB1): 'dd1_spr_begin_hook()',
        (15, 0xFA31): 'dd1_spr_cull_hook()',
        (13, 0xB701): ('jump', 'dd1_p1_clamp_hook()'),
        (11, 0xA8E0): ('jump', 'dd1_p1_edge_hook()'),
    },
    # Double Dragon II and III, 16:9 extended view (dd23_wide.c): the same for their sprites and players
    'dd2': {
        (15, 0xE7A9): 'dd2_spr_begin_hook()',
        (15, 0xEAB4): 'dd2_spr_cull_hook()',
        (12, 0x82F5): ('jump', 'dd2_p_clamp_hook()'),
        (14, 0xD0E6): 'dd2_oam_rev_hook()',  # the sprite list reversed (steady sprite order)
    },
    'dd3': {
        (14, 0xDBDB): 'dd3_spr_begin_hook()',
        (14, 0xDE95): 'dd3_spr_cull_hook()',
        (12, 0x850E): ('jump', 'dd3_p_clamp_hook()'),
        (14, 0xCE02): 'dd3_oam_rev_hook()',
    },
}


def hook_code(h):
    if isinstance(h, tuple):
        return '{ int np_ = %s; if (np_ >= 0) { C.pc = (uint16_t)np_; return; } }' % h[1]
    return '%s;' % h
GAME_INDEX = {'dd1': 0, 'dd2': 1, 'dd3': 2}


def gen_block(rom, b, prefix):
    name = '%s_B_%02X_%04X' % (prefix, b.bank, b.pc)
    out = ['static void %s(void) {' % name, '  uint16_t ea; (void)ea;']
    n = len(b.insns)
    for i, (p, op, v, ln) in enumerate(b.insns):
        mn, mode, _, _ = OPS[op]
        nxt = (p + ln) & 0xffff
        o16 = v
        if mn in BRANCH:
            o16 = (nxt + (v - 256 if v >= 128 else v)) & 0xffff
        c = Ctx(hexs(v & 0xff, 2), hexs(o16), hexs(p), hexs(nxt), True)
        lines, kind = emit(op, c)
        t, _ = dis(lambda a: rom.get(b.bank, a), p)
        out.append('  /* %04X %s */' % (p, t))
        if (b.bank, p) in HOOKS.get(prefix, {}):
            out.append('  ' + hook_code(HOOKS[prefix][(b.bank, p)]))
        for l in lines:
            out.append('  ' + l)
        last = i == n - 1
        if kind == 'end':
            break
        if kind == 'maybe_mapper':
            out.append('  if (g_mapChanged) { g_mapChanged = 0; C.pc = %s; return; }' % hexs(nxt))
        if last or kind == 'endw':
            out.append('  C.pc = %s; return;' % hexs(nxt))
            break
        out.append('  if (EVT()) { C.pc = %s; return; }' % hexs(nxt))
    out.append('}')
    return name, '\n'.join(out)


def gen_interp():
    """the fallback interpreter: one switch case per opcode, from the same templates"""
    out = ['// Generated by tools/recomp.py: 6502 interpreter (fallback for code not recompiled).',
           '#include "cpu_rt.h"', '',
           'void interp_step(void) {',
           '  uint16_t pc0 = C.pc, ea; (void)ea;'] +           ['  if (pc0 == 0x%04X && g_curGame == %d && g_prgBank[%d] == %d) %s' % (pc, GAME_INDEX[g], (pc >> 13) & 3, bk, hook_code(call))
           for g in sorted(HOOKS) for (bk, pc), call in sorted(HOOKS[g].items())] + [
           '  uint8_t op = RD(pc0);',
           '  uint8_t o8 = 0; uint16_t o16 = 0, npc; (void)o8; (void)o16;',
           '  switch (op) {']
    for op in range(256):
        if op not in OPS:
            out.append('  case 0x%02X: g_cpuJammed = 1; CYC(2); return;' % op)
            continue
        mn, mode, _, _ = OPS[op]
        n = MODE_LEN[mode]
        out.append('  case 0x%02X: {  /* %s %s */' % (op, mn, mode))
        if n == 1:
            out.append('    o8 = RD((uint16_t)(pc0 + 1)); o16 = o8;')
        elif n == 2:
            out.append('    o16 = (uint16_t)(RD((uint16_t)(pc0 + 1)) | RD((uint16_t)(pc0 + 2)) << 8); o8 = (uint8_t)o16;')
        out.append('    npc = (uint16_t)(pc0 + %d); C.pc = npc;' % (1 + n))
        if mn in BRANCH:
            out.append('    o16 = (uint16_t)(npc + (int8_t)o8);')
        c = Ctx('o8', 'o16', 'pc0', 'npc', False)
        lines, kind = emit(op, c)
        for l in lines:
            out.append('    ' + l)
        out.append('    return;')
        out.append('  }')
    out += ['  }', '}', '']
    return '\n'.join(out)


def load_banks(path, rom):
    # default: every switchable bank (blocks traced from a bank that is never mapped there are
    # just never used: the runtime looks blocks up by the bank actually mapped)
    sw = range(rom.nbanks - 2)
    if rom.mapper == 1:
        cands = {0: [b for b in sw if b % 2 == 0], 1: [b for b in sw if b % 2 == 1]}
    else:
        cands = {0: list(sw), 1: list(sw)}
    if path and os.path.exists(path):
        for line in open(path):
            line = line.split('#')[0].strip()
            if not line:
                continue
            w, rest = line.split(':')
            win = {'8000': 0, 'A000': 1}[w.strip().upper()]
            cands[win] = [int(x, 0) for x in rest.split()]
    return cands


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('rom')
    ap.add_argument('out')
    ap.add_argument('--entries', action='append', default=[])
    ap.add_argument('--save-entries')
    ap.add_argument('--banks')
    ap.add_argument('--prefix', default='cf')
    ap.add_argument('--blocks-per-file', type=int, default=1500)
    ap.add_argument('--dis', help='disassemble BANK:ADDR[:N]')
    ap.add_argument('--stub', action='store_true', help='no ROM for this game: write an empty table')
    a = ap.parse_args()
    if a.stub:
        P = a.prefix
        os.makedirs(a.out, exist_ok=True)
        for f in os.listdir(a.out):
            if f.startswith(P + '_gen_') and f.endswith('.c'):
                os.remove(os.path.join(a.out, f))
        with open(os.path.join(a.out, P + '_table.c'), 'w') as f:
            f.write('// Generated by tools/recomp.py: this game was built without its ROM.\n#include "cpu_rt.h"\n'
                    'const RecompEntry %s_recomp_table[] = {{0, 0, 0}};\nconst int %s_recomp_count = 0;\n'
                    'const char %s_recomp_rom_sha1[] = "";\n' % (P, P, P))
        with open(os.path.join(a.out, 'interp.c'), 'w') as f:
            f.write(gen_interp())
        print(P + ': no ROM, empty table')
        return
    rom = Rom(open(a.rom, 'rb').read())
    if rom.mapper not in (1, 4):
        sys.exit('expected an MMC1 (mapper 1) or MMC3 (mapper 4) ROM, got mapper %d' % rom.mapper)
    P = a.prefix
    if a.dis:
        parts = a.dis.split(':')
        bank, pc = int(parts[0], 0), int(parts[1], 16)
        cnt = int(parts[2]) if len(parts) > 2 else 40
        for _ in range(cnt):
            t, l = dis(lambda x: rom.get(bank, x), pc)
            print('%02X:%04X  %s' % (bank, pc, t))
            pc += l
        return
    cands = load_banks(a.banks, rom)

    work = []
    seen = set()
    entries = set()

    def push(bank, pc):
        if bank is None or not (0 <= bank < rom.nbanks) or pc < 0x8000:
            return
        k = (bank, pc)
        if k not in seen:
            seen.add(k)
            work.append(k)

    for vec in (0x1ffa, 0x1ffc, 0x1ffe):
        o = (rom.nbanks - 1) * 0x2000 + vec
        push(rom.nbanks - 1, rom.prg[o] | rom.prg[o + 1] << 8)
    for path in a.entries:
        if not os.path.exists(path):
            continue
        for line in open(path):
            parts = line.split()
            if len(parts) < 2:
                continue
            bank, pc = int(parts[0], 16), int(parts[1], 16)
            entries.add((bank, pc))
            push(bank, pc)

    blocks = {}
    while work:
        bank, pc = work.pop()
        b = trace_block(rom, bank, pc)
        if not b.insns:
            continue
        blocks[(bank, pc)] = b
        for sb, sp in b.succ:
            push(sb, sp)
        for win, t in b.calls:
            for cb in cands.get(win, []):
                push(cb, t)

    os.makedirs(a.out, exist_ok=True)
    for f in os.listdir(a.out):
        if f.startswith(P + '_gen_') and f.endswith('.c'):
            os.remove(os.path.join(a.out, f))
    keys = sorted(blocks)
    names = []
    hdr = '// Generated by tools/recomp.py from your ROM - do not distribute.\n#include "cpu_rt.h"\n\n'
    for fi in range(0, len(keys), a.blocks_per_file):
        chunk = keys[fi:fi + a.blocks_per_file]
        body = []
        for k in chunk:
            nm, code = gen_block(rom, blocks[k], P)
            names.append((k, nm, len(blocks[k].insns)))
            body.append(code)
        decl = '\n'.join('void %s_pub(void) { %s(); }' % (nm, nm) for (_, nm, _) in names[-len(chunk):])
        with open(os.path.join(a.out, '%s_gen_%03d.c' % (P, fi // a.blocks_per_file)), 'w') as f:
            f.write(hdr + '\n\n'.join(body) + '\n\n' + decl + '\n')
    with open(os.path.join(a.out, P + '_table.c'), 'w') as f:
        f.write(hdr)
        for (_, nm, _) in names:
            f.write('void %s_pub(void);\n' % nm)
        f.write('\nconst RecompEntry %s_recomp_table[] = {\n' % P)
        for ((bank, pc), nm, ni) in names:
            f.write('  {0x%06X, %d, %s_pub},\n' % (bank << 16 | pc, ni, nm))
        f.write('};\nconst int %s_recomp_count = %d;\n' % (P, len(names)))
        f.write('const char %s_recomp_rom_sha1[] = "%s";\n' % (P, rom.sha1))
    with open(os.path.join(a.out, 'interp.c'), 'w') as f:
        f.write(gen_interp())
    if a.save_entries:
        os.makedirs(os.path.dirname(os.path.abspath(a.save_entries)), exist_ok=True)
        with open(a.save_entries, 'w') as f:
            for bank, pc in sorted(entries):
                f.write('%02X %04X\n' % (bank, pc))
    ninsn = sum(len(b.insns) for b in blocks.values())
    print(P + ': recompiled %d blocks (%d instructions) from %d banks, %d logged entries'
          % (len(blocks), ninsn, len({k[0] for k in blocks}), len(entries)))


if __name__ == '__main__':
    main()
