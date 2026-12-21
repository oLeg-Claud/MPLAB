# Boot/archive acceptance

Scope: BK, Cart, DTR and IND, exact local Windows production sources. DTR's current `if (Ram.Restore(...))` already interprets true correctly. The NOR model `_Inc/tests/nor.hpp` is not a NAND model. Use offline builds and the host policy test first; no equipment was used.

| Scenario | Required behavior | Evidence |
|---|---|---|
| Boot with APP_WORK, valid EEPROM and complete last record | Continue the same trip at the following record, apply the restored time/RTC delta; preserve published records; do not format or implicitly create a trip. Keep reset count/cause semantics. | Host predicate for record alignment; AVR compile/source gate; reserved bench power-cycle, compare downloaded records and the reset journal. |
| Boot with APP_WORK, pending zero-record trip | Accept only coherent EEPROM trip identity/blocks, without wrap or skipping; do not erase as a substitute for recovery. | Host predicate for sane identity; bench reset before the first archived frame. |
| Boot with APP_DELAY, then delayed start/BEACON | Remain on the prepared trip, no second allocation; archive becomes writable only with a valid cursor. Clock/RTC and diagnostic service remain available. | Source gate; bench reset before and at delay expiry and separately exercise BEACON. |
| Mismatch, unreadable/erased metadata, failed NAND reset, ECC uncorrectable or incomplete record | Boot into responsive no-write/diagnostic behavior; no whole-chip format, replacement trip, erase, mark-bad write, or resumed logging that bypasses lack of trusted position. Never report fabricated frame counts. | Host ECC/tail predicate tests, source gate, AVR build; bench fault injection and read-only archive/EEPROM comparison. |
| Archive diagnosis (CMD_INFO/ERAM/READ_EE), including after failed mount | Queries do not launch formatting, trip allocation or program/erase; readable bytes are still available as the driver permits. Intent/diagnostics in EEPROM are distinct from archive mutation. | Source gate; physical SPI capture required to establish actual absence of NAND program/erase under faults. |
| Operator explicitly starts a new trip versus explicitly formats | A new trip can allocate only after an authorized start and trusted mount, not in a startup or read path. Whole-media format remains its own explicit validated command. Reboot during this workflow must preserve saved intent rather than starting another new trip. | Source-path inspection and target build. Bench only on an expendable test archive with known records and a backup. |
| Full/near wrap, bad block at boundary | Compare physical archive prefix and timestamps; no silent overwrite on failed restore. Assert blocked writer before application continues; distinguish policy, driver and physical NAND behavior. | Host rejects reserved/wrapped trip numbers; reserved bench cases for actual address/cursor and NAND status. |

Bench steps are deferred: use a spare image/device, read/back up archived records and EEPROM before reset tests; do not connect hardware or send a real clear/format command during this offline audit. Report target compilation, host predicates, and hardware observations as different levels of evidence.

## Repeatable offline commands

From the package directory in an x64 Visual Studio developer prompt, compile the host test against **the current candidate header**, not a previously copied file:

```bat
copy C:\path\to\candidate\_Inc\nand_archive_guard.hpp _Inc\nand_archive_guard.hpp
cl /nologo /O2 /EHsc /W4 /std:c++17 _Inc\tests\test_nand_archive_guard.cpp
test_nand_archive_guard.exe
python _Inc\tests\check_nand_boot_sources.py C:\path\to\candidate
```

The executable exercises only pure software guard functions in the production header. It is not a chip model and does not exercise all NAND I/O or simulate loss of power. Re-run the static gate after changing the real app command paths; it detects selected direct call relationships, not all behavior at runtime.

### Measured AVR record lengths

Using XC8 AVR GCC and local project headers, page size 4096: BK 128 B (every page aligns), IND 272 B (every 17th page); DTR 55 B (every 55th page). Cart uses 1547 B by default (every 1547th page); Multi-profile also uses 523 B for profile 0x60 or 331 B for 0x5D (every 523rd or 331st page). For a strictly aligned tail policy, these are mathematical eligibility periods, not measured reset rates. Three deployments need a bench gate to decide whether restrictive recovery is acceptable before flashing, and no arbitrary partial record may be synthesized to hide the gap.
