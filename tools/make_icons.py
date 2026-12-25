#!/usr/bin/env python3
"""Writes src/ui/icons.h from the pixel drawings below (no dependencies).

Each character is one block, drawn 2x2 pixels like the clouds. The navy
outline disappears on the sky and gives the icon an edge on a white bubble.
"""
import pathlib

PALETTE = {
    "N": 0x0B2858, "W": 0xF6FAFF, "B": 0x8DC9F6, "D": 0x2668B8, "C": 0x35D7FF,
    "Y": 0xFFD98A, "O": 0xF8B43C, "K": 0x8A5A1C, "R": 0xF36F7C, "G": 0x7ED6A7,
    "P": 0xC4B5FD, "S": 0x8D9AB4, "L": 0xCBD5E8, "M": 0x55627C,
}

ICONS = {
    "rock": """
....NNNN....
..NNLLSSNN..
.NLLLSSSSSN.
.NLLSSMMSSSN
NLLSSSMMSSSN
NLSSSSSSSSSN
NSSMMSSSSSSN
NSSMMSSSSMMN
NSSSSSSSSMMN
.NSSSSMSSSN.
..NNSSSSNN..
....NNNN....""",
    "feed": """
....NNNN....
..NNOOOONN..
.NOOOOOKOON.
.NOKOOOOOON.
NOOOOOOOOOON
NOOOOKOOOKON
NOOOOOOOOOON
NOKOOOOOOOON
.NOOOOKOOON.
.NOOKOOOOON.
..NNOOOONN..
....NNNN....""",
    "play": """
............
..NNN..NNN..
.NBBBNNBBBN.
NBBWBBBBBRBN
NBWWWBBBYBBN
NBBWBBBBBBBN
NBBBBBBBBBBN
NBBBNNNNBBBN
NBBN....NBBN
.NN......NN.
............
............""",
    "nearby": """
............
..NNNN......
.NOOOON.....
NOOOOOON....
NOWOWOONNN..
NOWOWONDDDN.
NOOOONDDDDDN
NOOOONDWDWDN
.NOOONDWDWDN
..NNNNDDDDDN
......NDDDN.
.......NNN..""",
    "coins": """
............
.......NNNN.
......NYYYYN
......NOOOON
......NYYYYN
.NNNN.NOOOON
NYYYYNNYYYYN
NOOOONNOOOON
NYYYYNNYYYYN
NOOOONNOOOON
.NNNN..NNNN.
............""",
    "clothes": """
.NNN....NNN.
NBBBNNNNBBBN
NBBBBBBBBBBN
NBBBBBBBBBBN
.NNBBBBBBNN.
..NBBBBBBN..
..NBBYYBBN..
..NBBYYBBN..
..NBBBBBBN..
..NBBBBBBN..
..NNNNNNNN..
............""",
    "mood": """
...NNNNNN...
..NYYYYYYN..
.NYYYYYYYYN.
NYYYYYYYYYYN
NYYNYYYYNYYN
NYYNYYYYNYYN
NYYYYYYYYYYN
NYYNYYYYNYYN
NYYYNNNNYYYN
.NYYYYYYYYN.
..NYYYYYYN..
...NNNNNN...""",
    "units": """
...NNNNNN...
..NGGGGGGN..
.NGGGNNGGGN.
NGGNNNNNNGGN
NGGNNGGGGGGN
NGGNNNNNGGGN
NGGGNNNNNGGN
NGGGGGGNNGGN
NGGNNNNNNGGN
.NGGGNNGGGN.
..NGGGGGGN..
...NNNNNN...""",
    "wifi": """
............
..NNNNNNNN..
.NCCCCCCCCN.
NCCNNNNNNCCN
NCNNCCCCNNCN
.NNCCNNCCNN.
..NCNNNNCN..
...NNCCNN...
....NCCN....
....NCCN....
.....NN.....
............""",
    "update": """
....NNNN....
....NGGN....
....NGGN....
.NNNNGGNNNN.
.NGGGGGGGGN.
..NGGGGGGN..
...NGGGGN...
....NGGN....
NNN..NN..NNN
NBNNNNNNNNBN
NBBBBBBBBBBN
NNNNNNNNNNNN""",
    "lock": """
...NNNNNN...
..NBBBBBBN..
..NBNNNNBN..
..NBN..NBN..
.NNNNNNNNNN.
NYYYYYYYYYYN
NYYYYNNYYYYN
NYYYYNNYYYYN
NOYYYNNYYYON
NOOOOOOOOOON
.NNNNNNNNNN.
............""",
    "wallet": """
............
..NNNNNNNN..
.NYYYYYYYYN.
NOOOOOOOOOON
NOOOOOONNNNN
NOOOOOONWWYN
NOOOOOONWYYN
NOOOOOOONNNN
NOKOOOOOOOON
NOOOOOOOOOON
.NNNNNNNNNN.
............""",
    "sound": """
............
.....N......
....NBN..C..
...NBBN...C.
NNNBBBN.C..C
NWWBBBN..C.C
NWWBBBN..C.C
NNNBBBN.C..C
...NBBN...C.
....NBN..C..
.....N......
............""",
    "mute": """
............
.....N......
....NBN.....
...NBBN.....
NNNBBBN.R..R
NWWBBBN..RR.
NWWBBBN..RR.
NNNBBBN.R..R
...NBBN.....
....NBN.....
.....N......
............""",
    "bolt": """
.....NNNNN..
....NYYYN...
...NYYYN....
...NYYN.....
..NYYYNNNN..
..NYYYYYYN..
..NNNNYYN...
....NOYN....
...NOON.....
...NON......
...NN.......
............""",
    "note": """
....NNNNNNNN
....NRRRRRRN
....NRRRRRRN
....NRNNNNRN
....NRN..NRN
....NRN..NRN
.NNNNRN.NNRN
NRRRRRNNRRRN
NRRRRRNRRRRN
NRRRRN.NRRRN
.NNNN...NNN.
............""",
    "plus": """
............
....NNNN....
....NCCN....
....NCCN....
.NNNNCCNNNN.
.NCCCCCCCCN.
.NCCCCCCCCN.
.NNNNCCNNNN.
....NCCN....
....NCCN....
....NNNN....
............""",
    "calendar": """
..NN....NN..
.NRRNNNNRRN.
NRRRRRRRRRRN
NRRRRRRRRRRN
NNNNNNNNNNNN
NWWWWWWWWWWN
NWDWWDWWDWWN
NWWWWWWWWWWN
NWDWWDWWOWWN
NWWWWWWWWWWN
NNNNNNNNNNNN
............""",
    # Small ones sit in the pet screen's stats row, always on white.
    "flame": """
....R...
...RR...
..RRR.R.
.RRORRR.
.ROOOORR
RROYYOOR
.ROYYYR.
..RRRR..""",
    "star": """
...OO...
...OO...
OOOYYOOO
.OYYYYO.
..OYYO..
.OYYYYO.
.OO..OO.
........""",
    "heart": """
.RR..RR.
RWRRRRRR
RWRRRRRR
RRRRRRRR
.RRRRRR.
..RRRR..
...RR...
........""",
}


def main():
    out = [
        "// Auto-generated from the drawings in tools/make_icons.py.",
        "// Do not edit by hand. Run: python3 tools/make_icons.py",
        "#pragma once",
        "#include <lvgl.h>",
        "",
    ]
    for name, art in ICONS.items():
        rows = art.strip("\n").split("\n")
        width = len(rows[0])
        assert all(len(r) == width for r in rows), name
        color, alpha = [], []
        for row in rows:
            for _ in range(2):
                for ch in row:
                    rgb = PALETTE.get(ch, 0)
                    assert ch in PALETTE or ch == ".", (name, ch)
                    v = (rgb >> 19 & 0x1F) << 11 | (rgb >> 10 & 0x3F) << 5 | rgb >> 3 & 0x1F
                    color += [v & 0xFF, v >> 8] * 2
                    alpha += [0xFF if ch != "." else 0] * 2
        data = color + alpha
        w, h = width * 2, len(rows) * 2
        out.append(f"inline const uint8_t icon_{name}_data[] = {{")
        for i in range(0, len(data), 24):
            out.append("  " + ",".join(f"0x{b:02X}" for b in data[i:i + 24]) + ",")
        out.append("};")
        out.append(f"inline const lv_image_dsc_t icon_{name} = {{")
        out.append(f"  {{ LV_IMAGE_HEADER_MAGIC, LV_COLOR_FORMAT_RGB565A8, 0, {w}, {h}, {w * 2}, 0 }},")
        out.append(f"  sizeof(icon_{name}_data), icon_{name}_data,")
        out.append("};\n")
    path = pathlib.Path(__file__).resolve().parent.parent / "src/ui/icons.h"
    path.write_text("\n".join(out))
    print(f"{path}: {len(ICONS)} icons")


if __name__ == "__main__":
    main()
