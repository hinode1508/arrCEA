# arrCEA v0.2 test results

Environment: Linux x86_64; GNU C, C++, Fortran 14.2.0; CMake 3.31.6. CEA 3.3.4 commit 4c5c612efa2002a94e3a5a1f33b1674d55c65340, from supplied archive. Release builds of CEA, standalone API worker, and app succeeded. Official CEA CLI compiled both databases successfully. PFUNIT unavailable/not enabled.

CTest: 2/2 passed (batch_tests and real_cea_tests). Mock batch tests preserve previous parse, error, timeout, cancellation checks. Real test: 5 single-Ar TP states (300–500 K, 1 bar), 1 equal-mass Ar/He TP state, 2 rejected inputs (negative temperature, nonexistent species), 1 native CLI Ar case. Verified ideal-gas density, Cp, gamma, mass fractions and TP state closure. At 300 K / 1 bar: density 1.601537553 kg/m³, Cp 0.5203333083 kJ/(kg K), gamma 1.666666667. Native output Cp 0.52033, gamma 1.66667. CEA basic solve gave gamma 1.050540084; with_partials fixed discrepancy. CLI raw output contained nonprintable tail after considered-products list; no correction made. API success status is not an independent elemental closure test.

Windows build and GUI unverified. No validation on other systems or modes; no independent broad CEA cross-validation or performance benchmarks. Upstream source was not modified. Worker only uses TP API.
bfdaf93a941dc1d296c1bf9247f5f02bb0e6caac72824feeda64ae2b549bf481  cea-3.3.4.zip

## Development build 0.9.0-dev

- Linux CMake release builds passed for arrCEA, the C API worker and NASA CEA 3.3.4. Both CTest groups passed.
- The real CEA suite checks a single-Ar sweep and an equal-mass Ar/He mixture against ideal-gas reference calculations. Checks include density, heat capacity, gamma, mass fractions, mole fractions and canonical TP state. The suite also checks that an invalid or unmatched deck does not prevent subsequent cases from running.
- A modified CEA thermodynamic input with a renamed inert Ar entry produced a separate database bundle. Its checksums verified and the TP solution agreed with the standard Ar benchmark. An invalid source failed without publishing a database bundle.
- Saved API and native projects ran from a separate working directory with six cases each. API cases converged, and native cases produced output for review.
- The distribution verifier extracted a Linux ZIP and ran both packaged backends from a separate working directory.
- The Windows x64 GUI and command-line app compiled and linked with MinGW. The full MSVC/Intel oneAPI build, bundled binaries on a clean Windows machine, and interactive use of the Windows GUI remain release checks. The official PFUNIT suite and additional chemistry benchmarks were outside the verified case set.


## Expanded CEA 3.3.4 coverage

- All six structured equilibrium modes were exercised against real CEA. HP, SP, TV, UV and SV reproduced the temperature, pressure and density of a TP Ar reference case.
- An inline Ar reactant reproduced the database Ar benchmark. An equal-mole Ar/He test verified product selection, mole-to-mass conversion, and positive viscosity, conductivity and Prandtl results.
- An ionized Ar case contained Ar⁺, an Ar/water case contained a seeded liquid phase, and the omit directive excluded liquid water from a warm vapor case. Additional low-temperature or seeded water cases encountered nonconvergence or a nonfinite CEA property and were flagged for numerical review.
- The native batch CLI executed all 14 upstream legacy decks. Every case generated a nonempty raw output and retained review-required status. An independent run of the upstream per-property comparison against the same solver reported 14/14 passing.
