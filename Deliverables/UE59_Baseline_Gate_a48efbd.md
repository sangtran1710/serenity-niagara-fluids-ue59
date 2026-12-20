# UE 5.9 baseline gate

- HLSL physics lint: PASS, 9 snippets, 0 errors, 0 warnings, 0.205 s.
- Niagara compile diagnostics: PASS, no compile errors, no compile warnings, all reported scripts up to date.
- Runtime contract probe: INCONCLUSIVE. The Forge runtime-contract call did not return within the hard timeout and the editor became unresponsive. The editor was terminated and relaunched cleanly with `Setup_And_Build_UE59.ps1`.
- No Niagara asset was mutated.

Next gate is deterministic native capture of the existing system at portrait `1080x1440` and neutral-grey `1:1`, followed by direct visual review. Runtime-contract probing must be retried only after the fresh editor handshake and with a bounded timeout.
