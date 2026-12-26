# include/

- `config.h` (Module 1): GPIO assignments, board bus settings and their compile-time checks. The authoritative pin map; `docs/HARDWARE.md` explains it.
- 1.5.0 adds, each with a compile-time range check (tested in `test/compile_fail`): `kTouchEdgeRing` (touch interrupt edge log, power of two 8..256, default 32), `kOledContrast` (0x10..0xFF, default 0x7F; a secondary heat measure, not a substitute for checking the OLED wiring and supply) and `kOledRetryMinMs` / `kOledRetryMaxMs` (OLED recovery backoff, 1 s .. 30 s). Also `kAnalyzeTimeoutMs` (120 s analysis guard), `kApiVersion` (2 since protocol v2; it was 1 earlier in 1.5.0 development) and `kFirmwareVersion` "1.5.0".

Protocol v2 (2026-12-16): `kApiVersion` = 2; `kNtpServer1..3` (`pool.ntp.org`, `time.google.com`, `time.cloudflare.com`) for SNTP (NetworkSupervisor). No pin, polarity or timing value changed.
