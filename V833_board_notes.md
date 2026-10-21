# V833 display board: test-pad findings

Board: T86_V213_ABD3 (DVR "4K" mirror/dash display)
SoC: Allwinner V833 + ESMT M15T2G16128A (256 MB DDR3)
Flash: Puya SPI NOR (on the other side of the same board)

## Measurements (5-pad cluster on the right edge + lone pad to its left)

| Pad | Reading | Likely role |
|---|---|---|
| Top pad of cluster | 0 V | GND |
| Second pad (line to the right) | 450 mV | Not UART; leave alone |
| Lone pad, left of cluster | 3.25 V idle; ~1.5 V for ~3 s after reset, then back to 3.25 V | Best TX candidate (boot log) |
| Middle cluster pad | 3.25 V | TX / RX / VCC / strap |
| Lower-left cluster pad | 3.25 V | TX / RX / VCC / strap |
| Lower-right cluster pad | 3.25 V | TX / RX / VCC / strap |
| Dot near V833 (by 24 MHz crystal) | ~350 mV | Clock/analog; not UART |
| Pad toward board center | ~837 mV running; 0 V after long-press power-off | Core power rail; do not connect |

Long-press on the power button shuts the board off.

## Next steps

1. Use a USB-to-serial adapter set to 3.3 V logic. Leave its VCC disconnected.
2. Connect adapter GND to the GND pad (or the USB-C shell).
3. Put adapter RX on the lone pad. Open a terminal at 115200 8N1 and press reset.
4. If you see garbage, try 921600 and then 1500000.
5. Once TX is confirmed, unplug the board and measure resistance from each remaining 3.25 V pad to GND:
   - Low (tens to hundreds of ohms): VCC. Never connect anything to it.
   - kilo-ohm range: RX candidate.
6. Connect adapter TX to the RX candidate and tap a key during boot to see if U-Boot stops at a prompt.
7. Back up the SPI flash with a SOIC clip before writing anything.
