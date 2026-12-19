# Self-test picture specs

One `<name>.json` for each picture the self-test asks for (`shot(name, kind)` in `menu/menu.cpp`). `tools/shotcheck.py`
compares the run's pictures against them: the format is at the top of that script. A picture with no spec here fails.
For a before and after of something drawn, a part asks `selftest: fixedpic NAME`: one fixed camera for both, see
`tools/live.py`.

A numbered picture, such as `keys-page-03`, uses `keys-page.json` when it has no spec of its own.

`tools/runsummary.py RUN...` sums up runs: checks that passed strict, passed accepted (with the reason), failed, and
flaky (not the same in every run).
