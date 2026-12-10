# 200cc speed class

Arcade, VS and Time Trial races can run at **200cc**: every racer, bots included, is about 20% faster. The SPEED screen (CLASSIC / 200CC) follows DIFFICULTY in Arcade, the player count in VS (single races and cups) and the Time Trial row, then goes to character select. It opens on the last pick, saved in `config.ini` as `[State] speed_class` (0 Classic, 1 200cc).

Adventure (relic races included), Battle and the attract demo always run at retail speed.


## Time Trial records

Classic records stay on the memory card. Each 200cc course has a separate records file and ghost, which loads automatically at the start. The staff ghosts and their unlocks are Classic only. Press L1 or R1 on the Time Trial High Scores page to switch class.

The speed cap and boost headroom are constrained by the retail signed 16-bit speed fields. Check Ultimate Speed Fire when changing them. Steering uses a smaller multiplier to preserve low-speed handling.
