# PicoSoft compatibility audit disposition

0.2.0 candidate. **22 fixed, 27 left.** Each numbered row tracks one finding or related group from the full audit, including earlier fixes. **Left** includes partial work and unverified claims; it does not mean no progress. Counts are groups, not APIs. Roadmap and performance recommendations refer back to the same rows rather than counting a finding twice.

## CPU, faults and loader

01. Fixed — CPU identification: no MMX, leaf 7 respects subleaf, logical CPU count and feature queries corrected. Incomplete AVX families stay hidden.
02. Fixed — split atomic and decoder cache locks released on fault.
03. Left — Interpreter fault recovery unwinds host mutex and rwlock acquisitions to the callback boundary (getenv regression). Resource cleanup, partial mutations and native API faults still need safe marshalling.
04. Fixed — UWOP_EPILOG slot length and dynamic x64 function tables.
05. Fixed — x64 virtual unwind recognizes epilogue suffixes, applies remaining stack adjustment/pops/return and skips handlers. Tested at every instruction of an add/pop/pop/ret epilogue.
06. Fixed — guest mapping trims use actual host pages; linked jumps and compiled loops check generation.
07. Fixed — Decoded instruction fetch is bounded by loaded executable section extents and committed code spans. A crossing into a non-code span raises execute AV at the missing byte; regression covers PE data, decommit and recommit. Dynamic protection limitations tracked in 27.
08. Fixed — LOCK CMP, operand-size MOVSXD, address-size LOOP/JECXZ, signed divide overflow and REX.W string lengths.
09. Fixed — Address-size overrides on MOVS/STOS/LODS/CMPS/SCAS use width-specific counters and indices. ENTER builds the nested display with a five-bit depth; ENTER/LEAVE honor operand size.
10. Left — Software extended significands for finite x87 add/sub/mul/div, packed BCD, FNSAVE/FRSTOR, SSE arithmetic FTZ/DAZ and API rounding isolation. Transcendentals, conversions, exception flags, exceptional operands, vector coverage and complete saved state remain.
11. Fixed — stack guard rearm on context restore, shared-page serialization, synchronized VEH snapshots, partial CPU allocations and extended TLS cleanup.
12. Left — Intel macOS write-fault bit unverified; supported Mac target is ARM64. The VEH list now grows; the runtime test goes beyond 256 entries.
13. Left — ARM64 x18 patching now follows reachable code from entry, symbols, exports, relocations and .pdata and skips branched-over literals; published patch tables are immutable. Indirect-only code, stripped binaries, dual-use data, missing addressing modes and trap cost still need a non-rewriting solution.
14. Fixed — ARM64 ExitThread tested with a worker returning a distinct exit code; DLL static TLS propagated to live threads; builtin ordinals, forwarded export depth and builtin architecture headers corrected.
15. Left — Native faults transfer NEON, FPCR/FPSR and condition flags through ARM64 CONTEXT. Tested vector and Z edits on macOS. Dispatch still runs on alternate signal stack; reentrancy and Linux signal paths need validation.
16. Left — up to 16 integer callback arguments and 32 inbound slots, but no general HFA, q-register, x8 aggregate-return or ARM64EC bridge.
17. Left — FreeLibrary retains images for outstanding pointers; true unload and detach need lifetime tracking. PEB/LDR paths improved, exact parameters and PE32 lists incomplete.
18. Left — ARM64 page-phase selection works for separable relocatable layouts. Other mixed pages still refused to preserve W^X. Jump buffers, common unwind recipes and vectored raises tested, not general prologue/epilogue unwinding, context restoration or C++ exceptions.
19. Left — PE32 supports a tested i686 subset, FS/TEB, minimal PEB, static TLS, stdcall/cdecl, VEH, SEH and selected C++ handlers, SysWOW64 and HKLM Software view selection. No complete pointer/structure marshalling, callbacks, fastcall/thiscall, virtual memory or installer support.
20. Left — BMI, RDRAND, PCLMUL, host AES rounds, VEX arithmetic, FMA and half conversion vectors tested. AVX/AVX2 coverage, extended state, floating exceptions, MMX, SHA and RDSEED incomplete.
21. Fixed — shared decoded pool and per-thread small lookup table, generation-aware linked branches and compare/test fusion.
22. Left — ARM64 baseline compiles hot self-linked register loops only. Decoded operations now use 64 bytes and pool-relative links; other blocks, x86-64 hosts and broader flag elimination remain interpreter work. Code changes require invalidation like FlushInstructionCache.

## Core, I/O and runtime

23. Fixed — h_get retains references; duplicate-close, mapping FD/truncation, completion port and final wait reference cleanup addressed.
24. Fixed — Private HeapCreate heaps own their allocations, validate membership, enforce size limits and release all blocks on destroy. Explicit heap locking, compaction, executable heap options and process-heap validation are unsupported.
25. Left — Replaced the 32-slot temporary ring with API-scoped scratch lists and per-callback fault cleanup. Nested callback regression exercises 96 environment queries. Escaping results and asynchronous consumers still need lifetime review.
26. Fixed — macOS copy no longer unlinks before validating; IsWow64Process writes its output.
27. Left — 4 KiB private commit/protection tracking, VirtualQuery coalescing, range validation, zero-on-recommit and per-page execute checks. Mixed host pages use union permissions; individual data access restrictions, guards on mixed pages and image protection changes remain inexact. A one-shot guard fault and automatic clearing are tested. Fixed PE32+ reservations can conflict with the host (see MSYS2 below).
28. Left — Job termination and kill-on-close snapshot children under lock and walk trees outside it; reaping waits for snapshot users. Added basic process ID list queries. Nested jobs and accounting remain unsupported.
29. Fixed — affinity shift bounds, dynamic timezone initialization, TLS reuse and TLS/FLS bitmap locking.
30. Left — tested suspended startup, command-line aliases and inherited file mappings. File and CRT descriptor inheritance is limited; general cross-process handles, launch options, alternate users and ConPTY remain incomplete.
31. Fixed — socket readiness filtered by direction, completion associations synchronized, timed overlapped result waiting, SO_LINGER and larger select sets handled.
32. Fixed — Winsock send and receive use a single vector up to the host IOV_MAX, retained across overlapped retries. UDP regression checks 40 fragments and truncation.
33. Fixed — named message/byte pipes, NOWAIT and named sections, regular file and anonymous pipe overlapped event/IOCP completion and cancellation paths. Legacy MinGW stream locks now have guest storage separate from host state.
34. Left — GUI message waits now join handle waits under the same wakeup lock; wait-all parks on the first missing file/event/semaphore without consuming other signals. Tested posted messages, wait-all timeout, local abandonment and APC delivery through SleepEx, object, pipe, named, Winsock and message waits. Mixed named wait-any, cross-process mutex abandonment, queue freshness and cancellation remain incomplete.
35. Fixed — text CR lookahead, scanf count widths, ANSI version values and standalone version-resource reads without module loading.
36. Left — Floating scanf now stops at non-token suffixes rather than losing bytes after 64 pushbacks. Tested 180-byte file suffix and hex exponent. Width, malformed-token and locale differences still need Windows differential tests.
37. Fixed — UTF-16 WinHTTP URL offsets and status-callback synchronization.
38. Left — HTTP/1.1 client only; other versions, chunked upload, complete request/date queries, pooled connections/workers, proxies, auth, cookies, WebSockets, client certificates and WinINet remain incomplete.
39. Left — host ROOT enumeration and verification, client Schannel, certificate EKU queries and selected Authenticode and BCrypt operations implemented; no personal-key import, server TLS, complete asymmetric crypto, KDFs or DPAPI.
40. Left — HKCR overlay, expandable values and deferred saves implemented; no registry notifications, complete corruption recovery, transactional concurrent writer merge or WAL.

## Desktop, shell and distribution

41. Left — GDI synchronization, SaveDC/RestoreDC, viewport offsets and rounded rectangles improved; concurrent object lifetime, hatch styles, mirroring and DIB formats remain incomplete.
42. Left — macOS clipboard bridging, modifier/middle mouse/wheel handling, window styles, nil-safe alerts and autorelease pools improved; live event loop and clipboard lifetime not tested under headless-only constraints.
43. Left — classic open/save and COM file pickers and in-process activation implemented. No general color/font dialogs, Linux portal, custom hooks or out-of-process COM.
44. Left — partial shell, OLE, controls, helper APIs and software graphics only. No complete automation/storage, rich editing, accessibility, printing, setup, DPI/monitor support, GDI+, live Linux desktop/fonts/clipboard, audio, accelerated graphics or GPU APIs.
45. Fixed — Linux aarch64 asset lookup, redirection token handling and recursive command switches.
46. Left — Added case-insensitive substitution, IF comparisons, SET /P, FOR /F ranges and remainder, FOR /R without directory-link traversal and loop path modifiers. Complex quoting, DOS wildcard semantics and full Windows parity remain unverified.
47. Fixed — Seek past extended DOS stubs, resolve mixed-case program components, read header and zero-filled RVAs and bound nested version records. Regression tests cover truncated inputs, overlay bytes and mixed-case lookups.
48. Left — The tested i686 Notepad++ NSIS installer and the installed editor’s headless save/reopen check passed. MSI database, cabinet extraction, custom actions, services and driver environment require new subsystems; no general installer compatibility.
49. Left — builtin names now use a hash table; PE32 signatures use offsets instead of pointers. The measured macOS executable is larger than installed 0.1.2. See the workload medians, not an overall speed claim.

### MinGit and MSYS2 on macOS ARM64

- MinGit BusyBox 2.56.1.windows.2: `GIT_TRACE=1` showed Git starting `busybox.exe -c ...` when there was no `sh.exe`. At the CreateProcessW boundary, the application name was NULL and the first token was already the path to `busybox.exe`, not `sh`. The child received that same token as argv[0]. BusyBox rejected `-c` as an applet. Calling that same binary with an explicit `sh -c "echo ok"` command line printed `ok`. Git for Windows resolves `sh` to the BusyBox binary in [compat/mingw.c](https://github.com/git-for-windows/git/blob/v2.56.1.windows.2/compat/mingw.c); [run-command.c](https://github.com/git-for-windows/git/blob/v2.56.1.windows.2/run-command.c) uses that path as the first token. The [Windows contract](https://learn.microsoft.com/windows/win32/api/processthreadsapi/nf-processthreadsapi-createprocessw) and [Wine source](https://gitlab.winehq.org/wine/wine/-/blob/master/dlls/kernelbase/process.c) distinguish the application from a supplied command line. Neither inserts a shell applet. This is source-based, not a native Windows or Wine run. With a copy of the supplied BusyBox named `sh.exe` on the guest PATH, local clone and host `git fsck` passed. PicoSoft does not rewrite the arguments.
- Standard MinGit: local clone passed, with matching HEAD and a clean host `git fsck`. The earlier error 487 was a real host address conflict. `vmmap` placed `0x800000000` in `commpage (reserved) 34d184000-fc0000000 [49.8G] ---/---`, not live dyld text. Resolving only that 8 GiB heap still left `MapViewOfFileEx 'shared.5'` (60,344 bytes) failing with 487 after probes from `0x1a0000000` to `0x1ffff0000`. Before starting statically linked x64 MSYS2/Cygwin guests, macOS (Apple Silicon) now releases only untagged, nonresident, inaccessible submap placeholders, limited to the 8.5 GiB heap window and 1 MiB of shared-section gaps. The test host's first usable section was `0x1a3710000`. No live host mappings are replaced. Machines with a different cache layout may still refuse those allocations.
- The shell also needs the static DLL attach flag, pre-entry APCs, stack growth after switching to a private reservation, a current directory in the PEB, native registry and SID helpers and actual standard handle names. An unclaimed duplicate pipe descriptor previously delayed EOF. `sh -c 'echo ok'` now works, but warnings about token/descriptor updates and FAST_CWD remain. `echo ok | cat` fails at fork: dropping the opaque startup block and rerunning the same command would launch another fresh shell recursively. PicoSoft rejects that unsupported replay; it does not implement MSYS2 process cloning.

### Roadmap cross-reference

Tier 0: 01–17, 23–38, 41–42, 45–47. Tier 1: 13–21, 28–34, 38–44, 46. Tier 2: 19–22, 41–44. Tier 3: 44, 48. Performance: 13, 21–22, 34–35, 38, 40, 49.

See [program checks and baseline measurements](COMPATIBILITY.md) for the current headless test scope.
