# PerfSentinel 4.0.0 migration fixture

The JSON and SQL files are a reduced export from the original analyzer using synthetic frames, loading data and telemetry. The metadata contains fictitious identifiers and values. Only the tables and rows needed by the migration tests are present. Tests recreate a temporary database from the repository fixture. Treat third-party archives strictly as read-only data and never execute SQL from them.

The longest retained frame took 80 ms. Request 99 ran for 65 ms. Its retained package used 18 ms of main-thread work and 24 ms of async work. Only one of three reported packages was retained. The separate cook sample contains one 150-byte package in two chunks.

`DefaultGame.ini` and `invocation.txt` are historical inputs. `MakeAgentFilter.txt` is a hand-written Blueprint clipboard example of the retired filter. Use [the migration instructions](../../../../UnrealExtendedPerfSentinel/Docs/AssetMigration.md) when checking the upgrade in an editor.
