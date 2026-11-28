# Wing Commander I-II Double Resolution Cockpit Font

Font by Trov, distributed under CC BY 4.0
([LICENSE.txt](LICENSE.txt), https://creativecommons.org/licenses/by/4.0/).
Contributed in [issue #29](https://github.com/neuromancer/wc1-re/issues/29)
on 2026-11-25 as `wc_2x_cockpit_font.zip`, last revised the same day with
reworked h, i and j (SHA-256
`e4e2bd07bfcada72bf83006800dbe36c467bb5a5d381f5d88af13db42097ae7e`). Its
fonts are kept unmodified here:

| File | From the archive | SHA-256 |
| --- | --- | --- |
| `cockpit-font-2x.bin` | `02_2x` | `481aa87d358cbf493648993fbd27573fdfbe2e2763c104ffc4d2d45074c3443f` |
| `cockpit-font-2x-de.bin` | `02_de_2x` | `981d28428ec7c69a6fb28a2212f63e3e687e94720516f4ba65579e51c61e8c35` |
| `cockpit-font-2x-es.bin` | `02_es_2x` | `1c263dc0104389bab43e82db52c8fcec7447573f0eddec44641bace2cef0887e` |
| `cockpit-font-2x-fr.bin` | `02_fr_2x` | `e032195034f955f6bc54190c304db3b4eec2ed03b27ab6967b1ad7c33efb41da` |

Each redraws FONTS.FNT's section 2, the 6-row cockpit font, at twice its size,
in the layout the game's decompressed fonts use: a 12-row height, ink colour
0xC6 and background 0, then each character's width and offset. Most letters
are twice the original's width; 8 is one column narrower, and X takes
Wing Commander II's shape instead of the first game's broken one.
Characters 0xF2-0xFF keep the original's symbols, doubled.

The variants add each language's letters to the English font: the German
fan patch's umlauts and sharp s, in code page 437; the Spanish catalog's
accented letters, ñ, ¡ and ¿, in Windows-1252, over the symbols at 0xF3 and
0xFA; and the French catalog's accented letters and ç in code page 437, with
ü, ä and ë besides. The Spanish and French ones also redraw Y, and the
French one J, as those catalogs do.

The hi-res HUD fonts option shows cockpit text in the variant that redraws
the cockpit font the game loaded: the original English one, the original with
the Spanish or French catalog's glyphs, or the German patch's. Builds embed
them as C data with `bin/compileHiResFont.py`; game installations need
nothing extra.
