#!/usr/bin/env python3
"""dis816.py - small 65816 disassembler for this project's LoROM image (reads the player's ROM; prints addresses and
mnemonics only).

    dis816.py ADDR24 [COUNT] [--m 0|1] [--x 0|1] [--rom FILE]

ADDR24 is a CPU address like 80:8E08 / 808E08 / $008E08. M/X are the starting width flags (1 = 8-bit); REP/SEP in
the stream update them (linear sweep, no branch following). Library use: decode(rom, pc24, m, x) -> (text, length).
"""
import os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# mode codes: imp, acc, immM, immX, imm8, dp, dpx, dpy, ind, indx, indy, indl, indly, sr, sry, abs, absx, absy, absl,
# abslx, rel8, rel16, absi, absix, absil, bm (block move), absj (jmp/jsr abs), stk
T = {}
def op(code, mn, mode): T[code] = (mn, mode)
_tab = """
00 BRK imm8|01 ORA indx|02 COP imm8|03 ORA sr|04 TSB dp|05 ORA dp|06 ASL dp|07 ORA indl|08 PHP imp|09 ORA immM|0A ASL acc|0B PHD imp|0C TSB abs|0D ORA abs|0E ASL abs|0F ORA absl
10 BPL rel8|11 ORA indy|12 ORA ind|13 ORA sry|14 TRB dp|15 ORA dpx|16 ASL dpx|17 ORA indly|18 CLC imp|19 ORA absy|1A INC acc|1B TCS imp|1C TRB abs|1D ORA absx|1E ASL absx|1F ORA abslx
20 JSR absj|21 AND indx|22 JSL absl|23 AND sr|24 BIT dp|25 AND dp|26 ROL dp|27 AND indl|28 PLP imp|29 AND immM|2A ROL acc|2B PLD imp|2C BIT abs|2D AND abs|2E ROL abs|2F AND absl
30 BMI rel8|31 AND indy|32 AND ind|33 AND sry|34 BIT dpx|35 AND dpx|36 ROL dpx|37 AND indly|38 SEC imp|39 AND absy|3A DEC acc|3B TSC imp|3C BIT absx|3D AND absx|3E ROL absx|3F AND abslx
40 RTI imp|41 EOR indx|42 WDM imm8|43 EOR sr|44 MVP bm|45 EOR dp|46 LSR dp|47 EOR indl|48 PHA imp|49 EOR immM|4A LSR acc|4B PHK imp|4C JMP absj|4D EOR abs|4E LSR abs|4F EOR absl
50 BVC rel8|51 EOR indy|52 EOR ind|53 EOR sry|54 MVN bm|55 EOR dpx|56 LSR dpx|57 EOR indly|58 CLI imp|59 EOR absy|5A PHY imp|5B TCD imp|5C JML absl|5D EOR absx|5E LSR absx|5F EOR abslx
60 RTS imp|61 ADC indx|62 PER rel16|63 ADC sr|64 STZ dp|65 ADC dp|66 ROR dp|67 ADC indl|68 PLA imp|69 ADC immM|6A ROR acc|6B RTL imp|6C JMP absi|6D ADC abs|6E ROR abs|6F ADC absl
70 BVS rel8|71 ADC indy|72 ADC ind|73 ADC sry|74 STZ dpx|75 ADC dpx|76 ROR dpx|77 ADC indly|78 SEI imp|79 ADC absy|7A PLY imp|7B TDC imp|7C JMP absix|7D ADC absx|7E ROR absx|7F ADC abslx
80 BRA rel8|81 STA indx|82 BRL rel16|83 STA sr|84 STY dp|85 STA dp|86 STX dp|87 STA indl|88 DEY imp|89 BIT immM|8A TXA imp|8B PHB imp|8C STY abs|8D STA abs|8E STX abs|8F STA absl
90 BCC rel8|91 STA indy|92 STA ind|93 STA sry|94 STY dpx|95 STA dpx|96 STX dpy|97 STA indly|98 TYA imp|99 STA absy|9A TXS imp|9B TXY imp|9C STZ abs|9D STA absx|9E STZ absx|9F STA abslx
A0 LDY immX|A1 LDA indx|A2 LDX immX|A3 LDA sr|A4 LDY dp|A5 LDA dp|A6 LDX dp|A7 LDA indl|A8 TAY imp|A9 LDA immM|AA TAX imp|AB PLB imp|AC LDY abs|AD LDA abs|AE LDX abs|AF LDA absl
B0 BCS rel8|B1 LDA indy|B2 LDA ind|B3 LDA sry|B4 LDY dpx|B5 LDA dpx|B6 LDX dpy|B7 LDA indly|B8 CLV imp|B9 LDA absy|BA TSX imp|BB TYX imp|BC LDY absx|BD LDA absx|BE LDX absy|BF LDA abslx
C0 CPY immX|C1 CMP indx|C2 REP imm8|C3 CMP sr|C4 CPY dp|C5 CMP dp|C6 DEC dp|C7 CMP indl|C8 INY imp|C9 CMP immM|CA DEX imp|CB WAI imp|CC CPY abs|CD CMP abs|CE DEC abs|CF CMP absl
D0 BNE rel8|D1 CMP indy|D2 CMP ind|D3 CMP sry|D4 PEI dp|D5 CMP dpx|D6 DEC dpx|D7 CMP indly|D8 CLD imp|D9 CMP absy|DA PHX imp|DB STP imp|DC JML absil|DD CMP absx|DE DEC absx|DF CMP abslx
E0 CPX immX|E1 SBC indx|E2 SEP imm8|E3 SBC sr|E4 CPX dp|E5 SBC dp|E6 INC dp|E7 SBC indl|E8 INX imp|E9 SBC immM|EA NOP imp|EB XBA imp|EC CPX abs|ED SBC abs|EE INC abs|EF SBC absl
F0 BEQ rel8|F1 SBC indy|F2 SBC ind|F3 SBC sry|F4 PEA abs|F5 SBC dpx|F6 INC dpx|F7 SBC indly|F8 SED imp|F9 SBC absy|FA PLX imp|FB XCE imp|FC JSR absix|FD SBC absx|FE INC absx|FF SBC abslx
"""
for row in _tab.strip().splitlines():
    for item in row.split("|"):
        c, mn, mode = item.split(); op(int(c, 16), mn, mode)


def to_file(pc24):
    """LoROM CPU address -> file offset (banks $00-$7D/$80-$FF, $8000-$FFFF)."""
    bank, addr = (pc24 >> 16) & 0x7F, pc24 & 0xFFFF
    if addr < 0x8000: raise ValueError("not ROM: %06X" % pc24)
    return bank * 0x8000 + (addr - 0x8000)


def decode(rom, pc24, m=1, x=1):
    b = lambda i: rom[to_file(pc24) + i]
    mn, mode = T[b(0)]
    size = {"imp": 1, "acc": 1, "immM": 2 if m else 3, "immX": 2 if x else 3, "imm8": 2, "dp": 2, "dpx": 2, "dpy": 2,
            "ind": 2, "indx": 2, "indy": 2, "indl": 2, "indly": 2, "sr": 2, "sry": 2, "abs": 3, "absx": 3, "absy": 3,
            "absl": 4, "abslx": 4, "rel8": 2, "rel16": 3, "absi": 3, "absix": 3, "absil": 3, "bm": 3, "absj": 3}[mode]
    v = sum(b(1 + i) << (8 * i) for i in range(size - 1))
    pcn = (pc24 & 0xFF0000) | ((pc24 + size) & 0xFFFF)
    fmt = {"imp": "", "acc": "A", "immM": "#$%0*X" % (2 * (size - 1), v), "immX": "#$%0*X" % (2 * (size - 1), v),
           "imm8": "#$%02X" % v, "dp": "$%02X" % v, "dpx": "$%02X,X" % v, "dpy": "$%02X,Y" % v, "ind": "($%02X)" % v,
           "indx": "($%02X,X)" % v, "indy": "($%02X),Y" % v, "indl": "[$%02X]" % v, "indly": "[$%02X],Y" % v,
           "sr": "$%02X,S" % v, "sry": "($%02X,S),Y" % v, "abs": "$%04X" % v, "absx": "$%04X,X" % v,
           "absy": "$%04X,Y" % v, "absl": "$%06X" % v, "abslx": "$%06X,X" % v,
           "rel8": "$%06X" % ((pcn & 0xFF0000) | ((pcn + (v - 256 if v > 127 else v)) & 0xFFFF)),
           "rel16": "$%06X" % ((pcn & 0xFF0000) | ((pcn + (v - 65536 if v > 32767 else v)) & 0xFFFF)),
           "absi": "($%04X)" % v, "absix": "($%04X,X)" % v, "absil": "[$%04X]" % v,
           "bm": "$%02X,$%02X" % (v & 0xFF, v >> 8), "absj": "$%04X" % v}[mode]
    return ("%s %s" % (mn, fmt)).strip(), size, mn, v


def main():
    a = sys.argv[1:]
    rom_path = os.path.join(ROOT, "original", "yyh.smc")
    m = x = 1
    if "--rom" in a: i = a.index("--rom"); rom_path = a[i + 1]; del a[i:i + 2]
    if "--m" in a: i = a.index("--m"); m = int(a[i + 1]); del a[i:i + 2]
    if "--x" in a: i = a.index("--x"); x = int(a[i + 1]); del a[i:i + 2]
    pc = int(a[0].replace(":", "").replace("$", ""), 16)
    count = int(a[1]) if len(a) > 1 else 24
    rom = open(rom_path, "rb").read()
    if len(rom) % 1024 == 512: rom = rom[512:]
    for _ in range(count):
        text, size, mn, v = decode(rom, pc, m, x)
        raw = " ".join("%02X" % rom[to_file(pc) + i] for i in range(size))
        print("%02X:%04X  %-12s %-18s M%dX%d" % (pc >> 16, pc & 0xFFFF, raw, text, m, x))
        if mn == "REP": m = 0 if v & 0x20 else m; x = 0 if v & 0x10 else x
        if mn == "SEP": m = 1 if v & 0x20 else m; x = 1 if v & 0x10 else x
        pc = (pc & 0xFF0000) | ((pc + size) & 0xFFFF)


if __name__ == "__main__":
    main()
