# Contributing

Needs Clack 0.10.13, and MinGW-w64 for the end-to-end tests. Before a pull request:

```sh
clack build --release . && clack test . && clack verify --strict . && scripts/e2e.sh
```

A Windows function is one `API(Name)` in `platform/picosoft_win32.c`. Add a check for it to `tests/windows`.
