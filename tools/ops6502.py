"""6502 opcode table (official opcodes + the common unofficial NOP/KIL forms)."""
# mnemonic, mode, base cycles, page-cross penalty
_T = """
00 BRK imp 7 0|01 ORA izx 6 0|05 ORA zp 3 0|06 ASL zp 5 0|08 PHP imp 3 0|09 ORA imm 2 0|0A ASL acc 2 0|0D ORA abs 4 0|0E ASL abs 6 0
10 BPL rel 2 0|11 ORA izy 5 1|15 ORA zpx 4 0|16 ASL zpx 6 0|18 CLC imp 2 0|19 ORA aby 4 1|1D ORA abx 4 1|1E ASL abx 7 0
20 JSR abs 6 0|21 AND izx 6 0|24 BIT zp 3 0|25 AND zp 3 0|26 ROL zp 5 0|28 PLP imp 4 0|29 AND imm 2 0|2A ROL acc 2 0|2C BIT abs 4 0|2D AND abs 4 0|2E ROL abs 6 0
30 BMI rel 2 0|31 AND izy 5 1|35 AND zpx 4 0|36 ROL zpx 6 0|38 SEC imp 2 0|39 AND aby 4 1|3D AND abx 4 1|3E ROL abx 7 0
40 RTI imp 6 0|41 EOR izx 6 0|45 EOR zp 3 0|46 LSR zp 5 0|48 PHA imp 3 0|49 EOR imm 2 0|4A LSR acc 2 0|4C JMP abs 3 0|4D EOR abs 4 0|4E LSR abs 6 0
50 BVC rel 2 0|51 EOR izy 5 1|55 EOR zpx 4 0|56 LSR zpx 6 0|58 CLI imp 2 0|59 EOR aby 4 1|5D EOR abx 4 1|5E LSR abx 7 0
60 RTS imp 6 0|61 ADC izx 6 0|65 ADC zp 3 0|66 ROR zp 5 0|68 PLA imp 4 0|69 ADC imm 2 0|6A ROR acc 2 0|6C JMP ind 5 0|6D ADC abs 4 0|6E ROR abs 6 0
70 BVS rel 2 0|71 ADC izy 5 1|75 ADC zpx 4 0|76 ROR zpx 6 0|78 SEI imp 2 0|79 ADC aby 4 1|7D ADC abx 4 1|7E ROR abx 7 0
81 STA izx 6 0|84 STY zp 3 0|85 STA zp 3 0|86 STX zp 3 0|88 DEY imp 2 0|8A TXA imp 2 0|8C STY abs 4 0|8D STA abs 4 0|8E STX abs 4 0
90 BCC rel 2 0|91 STA izy 6 0|94 STY zpx 4 0|95 STA zpx 4 0|96 STX zpy 4 0|98 TYA imp 2 0|99 STA aby 5 0|9A TXS imp 2 0|9D STA abx 5 0
A0 LDY imm 2 0|A1 LDA izx 6 0|A2 LDX imm 2 0|A4 LDY zp 3 0|A5 LDA zp 3 0|A6 LDX zp 3 0|A8 TAY imp 2 0|A9 LDA imm 2 0|AA TAX imp 2 0|AC LDY abs 4 0|AD LDA abs 4 0|AE LDX abs 4 0
B0 BCS rel 2 0|B1 LDA izy 5 1|B4 LDY zpx 4 0|B5 LDA zpx 4 0|B6 LDX zpy 4 0|B8 CLV imp 2 0|B9 LDA aby 4 1|BA TSX imp 2 0|BC LDY abx 4 1|BD LDA abx 4 1|BE LDX aby 4 1
C0 CPY imm 2 0|C1 CMP izx 6 0|C4 CPY zp 3 0|C5 CMP zp 3 0|C6 DEC zp 5 0|C8 INY imp 2 0|C9 CMP imm 2 0|CA DEX imp 2 0|CC CPY abs 4 0|CD CMP abs 4 0|CE DEC abs 6 0
D0 BNE rel 2 0|D1 CMP izy 5 1|D5 CMP zpx 4 0|D6 DEC zpx 6 0|D8 CLD imp 2 0|D9 CMP aby 4 1|DD CMP abx 4 1|DE DEC abx 7 0
E0 CPX imm 2 0|E1 SBC izx 6 0|E4 CPX zp 3 0|E5 SBC zp 3 0|E6 INC zp 5 0|E8 INX imp 2 0|E9 SBC imm 2 0|EA NOP imp 2 0|EC CPX abs 4 0|ED SBC abs 4 0|EE INC abs 6 0
F0 BEQ rel 2 0|F1 SBC izy 5 1|F5 SBC zpx 4 0|F6 INC zpx 6 0|F8 SED imp 2 0|F9 SBC aby 4 1|FD SBC abx 4 1|FE INC abx 7 0
1A NOP imp 2 0|3A NOP imp 2 0|5A NOP imp 2 0|7A NOP imp 2 0|DA NOP imp 2 0|FA NOP imp 2 0
80 NOP imm 2 0|82 NOP imm 2 0|89 NOP imm 2 0|C2 NOP imm 2 0|E2 NOP imm 2 0
04 NOP zp 3 0|44 NOP zp 3 0|64 NOP zp 3 0|14 NOP zpx 4 0|34 NOP zpx 4 0|54 NOP zpx 4 0|74 NOP zpx 4 0|D4 NOP zpx 4 0|F4 NOP zpx 4 0
0C NOP abs 4 0|1C NOP abx 4 1|3C NOP abx 4 1|5C NOP abx 4 1|7C NOP abx 4 1|DC NOP abx 4 1|FC NOP abx 4 1
EB SBC imm 2 0
"""
OPS = {}
for line in _T.strip().splitlines():
    for ent in line.split('|'):
        o, mn, mode, cyc, pen = ent.split()
        OPS[int(o, 16)] = (mn, mode, int(cyc), int(pen))
MODE_LEN = {'imp': 0, 'acc': 0, 'imm': 1, 'zp': 1, 'zpx': 1, 'zpy': 1, 'izx': 1, 'izy': 1, 'rel': 1,
            'abs': 2, 'abx': 2, 'aby': 2, 'ind': 2}


def dis(get, pc):
    """returns (text, length) for the instruction at pc; get(addr) reads a byte"""
    op = get(pc)
    if op not in OPS:
        return ('.db $%02X' % op, 1)
    mn, mode, _, _ = OPS[op]
    n = MODE_LEN[mode]
    v = get(pc + 1) if n == 1 else (get(pc + 1) | get(pc + 2) << 8 if n == 2 else 0)
    f = {'imp': '', 'acc': 'A', 'imm': '#$%02X' % v, 'zp': '$%02X' % v, 'zpx': '$%02X,X' % v,
         'zpy': '$%02X,Y' % v, 'izx': '($%02X,X)' % v, 'izy': '($%02X),Y' % v,
         'rel': '$%04X' % ((pc + 2 + (v - 256 if v >= 128 else v)) & 0xffff),
         'abs': '$%04X' % v, 'abx': '$%04X,X' % v, 'aby': '$%04X,Y' % v, 'ind': '($%04X)' % v}[mode]
    return (mn + (' ' + f if f else ''), 1 + n)
