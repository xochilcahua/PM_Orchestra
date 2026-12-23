# Mac validators

All logs are under `evidence/53/validators/`. Commands follow `tests/acceptance/t10_check.sh`; the AU component was installed into the user Components folder only if absent, validated, and removed again; the CLAP and Components folders were empty before and after.

| Validator | Command | Result | Log |
|---|---|---|---|
| clap-validator 0.4.1 | `.cache/clap-validator/0.4.1/clap-validator validate "build/oc/pm_orchestra_assets/PM Orchestra.clap"` (SHA-256 verified `719a0248...b89282d`) | 44 tests run, 36 passed, 0 failed, 8 skipped | `clap-validator-macos.txt` |
| VST3 SDK validator | `build/oc/validator-build/bin/Debug/validator "build/oc/pm_orchestra_assets/PM Orchestra.vst3"` built by `cmake --build build/oc --target vst3_validator` | Result: 47 tests passed, 0 tests failed | `vst3-validator-macos.txt`, `vst3-validator-build.txt` |
| auval -strict | `auval -strict -v aumu Pmor PmOA` on `build/oc/pm_orchestra_assets/PM Orchestra.component` | AU VALIDATION SUCCEEDED | `auval.txt` |

Component Info.plist reports type `aumu`, subtype `Pmor`, manufacturer `PmOA`; `codesign --verify --deep --strict` passes for the CLAP, VST3 and AU bundles.
