# Lesson 1 Golden Scenarios

Hand-computed reference scenarios. They are the specification the matching
engine is checked against, so do not edit expected values to make a test pass.

| File | Scenario | Status |
|---|---|---|
| `lesson1_worked_example.json` | 4-event worked example from Lesson 1 Section E | All events replayed in `tests/unit/lesson1_worked_example_test.cpp`. E2 is submitted as a real market IOC order. |
| `lesson1_hand_simulation.json` | 5-event hand simulation from Lesson 1 Section H: initial book, all 5 events, spread in ticks and dollars, the cancel/expire of the 600 unfilled IOC shares in E5, and full `original = filled + cancelled + resting` accounting | All events E1–E5 replayed in `tests/unit/lesson1_hand_simulation_test.cpp`, including E5's 600 cancelled IOC shares. One known discrepancy: `summary_after_e5.total_traded_qty` says 950, but the file's own expected trades and order accounting both give 850. The test checks 850. |

Prices are integer ticks (`$0.01` per tick). The `status` field in each file
records how much of the scenario the engine can currently reproduce.
