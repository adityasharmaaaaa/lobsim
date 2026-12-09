# Lesson 1 Golden Scenarios

Hand-computed reference scenarios. They are the specification the matching
engine is checked against, so do not edit expected values to make a test pass.

| File | Scenario | Status |
|---|---|---|
| `lesson1_worked_example.json` | 4-event worked example from Lesson 1 Section E | Replayed in `tests/unit/lesson1_worked_example_test.cpp`. Event E2 is a market order; it fills completely, so a marketable limit at 10004 stands in for it until market orders exist. |
| `lesson1_hand_simulation.json` | 5-event hand simulation from Lesson 1 Section H: initial book, all 5 events, spread in ticks and dollars, the cancel/expire of the 600 unfilled IOC shares in E5, and full `original = filled + cancelled + resting` accounting | Events E1–E4 match the engine. E5 needs a market/IOC order (600 shares must expire, not rest), so this becomes an automated acceptance test in the next phase. |

Prices are integer ticks (`$0.01` per tick). The `status` field in each file
records how much of the scenario the engine can currently reproduce.
