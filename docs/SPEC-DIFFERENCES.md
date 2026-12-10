# Where the code differs from the spec

Found while writing [ARCHITECTURE.md](ARCHITECTURE.md). Each needs a decision: change the code or change the spec.

| # | Spec says | Code does |
|---|---|---|
| 1 | SPEC rule 9: maximum loop 60 s | A 64,000-tick buffer: 32.8 s at the bottom Clock step. BEHAVIOUR.md describes the same, so SPEC rule 9 is the one out of step |
| 2 | SPEC rule 5: smooth continuous parameters over about 20 ms | Mix and Dry Kill glide over 20 ms. Time, Modify and Length glide per tick: about 8 ms at the top Clock step, about 260 ms at the bottom |
| 3 | SPEC plugin table: routing is "wet into loop, loop into wet, parallel" | Input, Both, Loop, as in BEHAVIOUR.md |
| 4 | BEHAVIOUR.md: the looper "keeps capturing the wet output" | It records input + wet |
| 5 | SPEC plugin table: a Level per channel | Level Balance between wet and loop, as in BEHAVIOUR.md |
| 6 | No limit on reverb length | At the bottom Clock step the reverb Time readout reaches about 700 s |
