# Project 3 behaviour changes

Base: `submit the-abyssal-balance.zip`. All safety work from that version is kept.
Full diff: `the-abyssal-balance-fixed.patch`.

## What changed

| Area | Before | After |
|---|---|---|
| Failed submission | "Submitted / Incorrect", stuck until Reset | "Level: NNN / Failed. Retry"; drain pump runs at 80% for 1.5 s (never below empty), then pumps stop and the same game returns to BALANCING |
| Failed camera/OCR read | "Read failed", stuck until Reset | "Read failed / Retrying..."; after 0.5 s the read restarts with a fresh handshake (`REWARD1` is sent again, so the laptop's `--game` mode repeats automatically) |
| Correct submission | "Submitted / Correct!" | "Level: NNN / Reading code..." |
| Code shown | Text over two rows | "Code Captured:" / text (texts over 16 characters keep the two-row layout) |

Constants (`src/main.c`): `PENALTY_DRAIN_PERCENT = 80`, `FAILURE_PENALTY_US = 1500000`,
`READ_RETRY_US = 500000`. They match the Simulink model's `penaltyPWM`,
`failureRecoveryTime` and `rewardRetryDelay`.

## Safety rules kept
- Reset during the penalty or a retry wait cancels it and starts the normal reset drain.
- A sensor error during the penalty latches FAULT with outputs off.
- The penalty never fills and never drains an empty tank; pumps stop before BALANCING resumes.
- Penalty-complete and retry events must carry the current session id; stale ones are ignored.
- FAULT is still permanent.

## Not changed (team decisions)
- Submission tolerance is `WATER_LEVEL_TOLERANCE = 25` on the 0..1000 scale (Project 3 gives "± 3" as an example).
- Any RFID target 0..1000 is accepted.

## Tests
`tests/Integration_Test/test_coordinator.c`: old checks that asserted "no recovery" and the old
screen text were updated; `test_failure_penalty` and `test_read_retry` were added.
Host results: StateMachine_Test 685 checks, Stage2Integration_Test 1019 checks, 0 failures.

## Still to do on hardware
- Check that 80% for 1.5 s removes a sensible amount of water; tune `PENALTY_DRAIN_PERCENT`.
- Run the laptop with `ocr.py --game` and confirm a failed read retries on its own.
- `docs/curriculum-exceptions.md` may need an entry for using `pump_apply` in FAILURE_RECOVERY.
