# Validation evidence

All original evidence is retained. The categories below distinguish numerical comparison, host simulation, static build checks and recorded physical tests.

| File or directory | Purpose |
|---|---|
| `matlab_vectors.csv` | 48,917 MATLAB reference cases for C++ comparison |
| `host_tests.log` | Original host test output |
| `host_tests_repository_check.log` | Independent Linux/GCC 14.2 rerun during repository preparation |
| `on_target_matlab.csv` | 12 fixed MATLAB reference cases |
| `on_target_selftest.md` | Recorded SM1 and SM2 results against MATLAB |
| `hardware/` | Timestamped serial captures and flash logs, including failed attempts |
| `../build_logs/` | Original nine compiled configurations and SHA-256 manifests |

The hardware evidence is from two boards powered via USB, with every gate output disabled. A virtual module or virtual current is not a physical measurement. The timing budget for ten modules is calculated, not measured. No additional hardware test or firmware rebuild was performed during repository preparation.

See [VALIDATION_REPORT.md](../VALIDATION_REPORT.md) for complete result tables and test limits, and [the V3 session history](../documentation/VALIDATION_REPORT_V3_history.md) for the debugging sequence.
