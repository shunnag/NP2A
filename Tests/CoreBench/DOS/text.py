"""Original PC-98 text attribute chart and an independent 640 x 400 oracle.
Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
CURSOR = 12*80+39
TAG = "T98:READY"
PHASES = ("block", "underline", "pitch", "plain", "wide", "narrow", "no-rules", "rules")


def attributes():
    # ST clear hides every glyph. Use only the attribute circuitry.
    cells = bytearray(80*25)

    def place(x, y, ink, value=4):
        assert 0 <= x < 80 and 0 <= y < 25
        cells[y*80+x] = ink*32 + value

    def rect(x, y, w, h, ink):
        for row in range(y, y+h):
            for i in range(x, x+w):
                place(i, row, ink)

    def rule(x, y, w, ink):
        for i in range(x, x+w):
            place(i, y, ink, 8)
        place(x+w, y, ink, 0)

    rect(0, 0, 80, 1, 1)
    rect(0, 24, 80, 1, 1)
    for x in range(0, 80, 4):
        place(x, 0, 5)
        place(x+3, 24, 5)
    for y in range(1, 24):
        for x in (1, 78):
            place(x, y, 5, 16)
    # 5-by-7 glyphs, two 8 x 16 cells per square module.
    for i, glyph in enumerate(("1f040404040404", "0e11110f01020c", "0e11110e11110e")):
        for y, bits in enumerate(bytes.fromhex(glyph)):
            for x in range(5):
                if bits & (16 >> x):
                    rect(23 + 12*i + 2*x, 2+y, 2, 1, (5, 7, 6)[i])
    for k in range(7):
        for x in (5, 60):
            rect(x, 2+k, 15-2*k, 1, (1, 3, 2, 6, 4, 5, 7)[k])
    rule(4, 9, 70, 5)
    # Keep the cursor target blank, with white foreground on the hidden cell.
    for i in range(3):
        rect(30+i, 10+i, 2, 1, 6)
        rect(30+i, 14-i, 2, 1, 6)
        rect(47-i, 10+i, 2, 1, 6)
        rect(47-i, 14-i, 2, 1, 6)
    for x in (35, 43):
        for y in (11, 12, 13):
            place(x, y, 5, 16)
    rule(35, 10, 8, 5)
    rule(35, 13, 8, 5)
    for x in (35, 43):
        place(x, 13, 5, 24 if x == 35 else 16)
    place(39, 12, 7, 0)
    for x in (5, 53):
        for j, c in enumerate((7, 6, 5, 4, 3, 2, 1)):
            rect(x + 3*j, 12, 3, 1, c)
    rule(4, 14, 70, 5)
    # Lines crossing the visible edge and alternating colour boundaries.
    for x in range(80):
        c = (1, 3, 5, 7, 6, 4, 2, 7)[x//10]
        place(x, 16, c)
        place(x, 17, c, 8)
        place(x, 18, c, 16)
        place(x, 19, c, 24)
        if (x//(1 << (x//20))) % 2:
            for y in (20, 21, 22):
                place(x, y, c)
    rule(4, 23, 70, 5)
    return bytes(cells)


def build(assemble, folder, scratch):
    attrs = attributes()
    (scratch / "pattern.inc").write_text("".join(
        ".byte " + ",".join(map(str, attrs[i:i+20])) + "\n" for i in range(0, len(attrs), 20)
    ), encoding="ascii")
    program = assemble(folder / "t98.S", ["-I", str(scratch)])
    if not 0 < len(program) < 8192:
        raise ValueError("T98.COM size")
    return program, TAG.ljust(2000).encode("utf-16le") + attrs


def render(memory, phase):
    # Derive the colour of each output pixel from a cell and its left neighbour.
    mode = PHASES[phase]
    pitch = 78 if mode == "pitch" else 80
    cell = 16 if mode == "wide" else 8
    top = {"block": 0, "underline": 13, "pitch": 13}.get(mode, 16)
    attrs = memory[4000:]
    assert len(attrs) == 2000
    palette = [bytes(255 if c & b else 0 for b in (2, 4, 1)) for c in range(8)]
    rgb = bytearray()
    for y in range(400):
        fy = y % 16
        start = (y//16)*pitch
        for x in range(640):
            address = start + (x//cell)*(cell//8)
            a = attrs[address]
            on = bool(a & 4) ^ (address == CURSOR and fy >= top)
            if mode != "no-rules" and (a & 16) and x % 8 == 4:
                on = True
            if fy == 15 and x >= 4 and attrs[start + ((x-4)//cell)*(cell//8)] & 8:
                on = True
            rgb.extend(palette[a >> 5 if on else 0])
    return bytes(rgb)
