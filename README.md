# arrCEA — NASA CEA 3.3.4 batch workspace (development preview)

**[下載 Windows x64 免安裝版 · Download portable Windows x64 ZIP](https://raw.githubusercontent.com/hinode1508/arrCEA/refs/heads/downloads/windows-x64/arrCEA-windows-x64.zip)**

Extract `arrCEA-windows-x64.zip` in full and open `arrCEA.exe`. The portable ZIP includes the CEA solver, databases, worker and runtime DLLs.

Native Win32/C++17 application and portable batch CLI. This release includes the **unchanged uploaded CEA 3.3.4 source ZIP** (commit 4c5c612efa2002a94e3a5a1f33b1674d55c65340), builds the official CLI, shared C API and compiled thermodynamic/transport databases, and adds a standalone C API worker. No CPROPEP numerical source/database. No Qt, Python or Java runtime is required. Linux builds the batch CLI, not the Win32 GUI.

## Build

Linux: CMake >=3.19, GCC/G++ and gfortran (tested GNU 14.2), make. Run `bash Build_Linux.sh`. It extracts the vendored source, builds CEA, builds the worker separately, builds the app, runs two test groups and installs to `dist`. Fortran runtime dependencies must be present on the target Linux system.

Windows release builds: use `bash Build_Windows_MinGW.sh` on Linux with CMake, GNU Make, a MinGW-w64 x86-64 GCC/G++/GFortran toolchain, and x86-64 Wine. The script builds the GUI and both CEA backends, compiles databases with the Windows CEA binary, and runs both backends from the extracted ZIP under Wine before writing `arrCEA-windows-x64.zip`. Override `MINGW_CC`, `MINGW_CXX`, `MINGW_FC`, `MINGW_STRIP`, or `WINDOWS_RUNNER` if your toolchain uses different names.

The legacy Windows scripts remain available for developers with an existing MSVC/Intel oneAPI installation.

## Thermochemical case model and execution modes

Every expanded case retains its ID, sweep metadata and original input. The batch runner recognizes the structured headers shown below and previews the associated mode. Other decks use NASA CEA's native format. Use one backend per batch.

**Native CEA:** select `dist/cea/bin/cea[.exe]` and leave C API mode unchecked. The batch runner passes the deck to the unmodified CEA executable, retaining native output and auxiliary files in the job directory. This route supports the full native CEA input language, including multi-state schedules, reactant definitions, equilibrium, rocket, shock and detonation decks. Status `OUTPUT_REVIEW_REQUIRED` indicates successful process execution and a nonempty output file. Read the solver output for convergence and warnings.

**Structured equilibrium C API:** select `dist/cea/bin/arrcea_api_worker[.exe]` and enable C API mode. Each deck describes a single equilibrium problem. A batch can mix structured modes:

| Mode | First constraint | Second constraint |
| --- | --- | --- |
| `ARRCEA_TP_V1` | Temperature | Pressure |
| `ARRCEA_HP_V1` | `enthalpy_kJ_kg` | Pressure |
| `ARRCEA_SP_V1` | `entropy_kJ_kgK` | Pressure |
| `ARRCEA_TV_V1` | Temperature | `volume_m3_kg` |
| `ARRCEA_UV_V1` | `internal_energy_kJ_kg` | `volume_m3_kg` |
| `ARRCEA_SV_V1` | `entropy_kJ_kgK` | `volume_m3_kg` |

Use `temperature_K` or `temperature_C` for temperature and `pressure_bar`, `pressure_kPa`, `pressure_MPa`, or `pressure_atm` for pressure. Supply a numeric value after each field name. Energy and entropy use CEA's database reference state. The worker converts to the units expected by CEA and checks both fixed constraints on return.

```text
ARRCEA_TP_V1
temperature_K 300
pressure_bar 1
species Ar 1
```

Add one or more `species NAME AMOUNT` entries with positive amounts. Names may be quoted. An inline reactant can be declared as `reactant NAME AMOUNT ELEMENT COEFFICIENT ...`. CEA calculates the molecular weight from the elemental formula. Inline reactant enthalpy and temperature overrides are available in native-format cases. The optional `basis mass` (default) or `basis mole` applies to the whole composition. Optional fields include `transport yes`, `ions yes`, `trace VALUE`, `only NAME ...` or `omit NAME ...`, and `insert NAME ...` for initial condensed species. For advanced control over native cases, use a CEA-format deck.

The runner preserves malformed or mismatched decks in `case.inp`, records a diagnostic in `process.log`, and marks them `INVALID_INPUT` before invoking CEA. Subsequent cases continue. The worker uses `cea_eqsolver_solve_with_partials`, checks CEA's convergence flag, checks both state constraints, and checks species fractions for finite values and closure.

The Windows equilibrium form can save validated decks in all six modes. Choose the two state fields and enter one species and mass amount per line. Add the saved deck to the manifest and select C API mode. Edit the deck text to use optional C API directives.

## Rocket sweep in the Windows GUI

Click **Rocket sweep…**. Enter CEA species names and weights in grams in the side-by-side **Fuel** and **Oxidizer** panels. Each panel accepts up to six ingredients and displays the total weight. Blank rows are optional. arrCEA normalizes each panel independently to define its composition, and the O/F list sets the mass ratio between the two blends. Under **Operating conditions**, enter chamber pressure in bar and the initial temperature of each blend in Kelvin. Enter the O/F mass-ratio points and the supersonic expansion ratios `Ae/At` as two space- or comma-separated lists. The native equilibrium rocket solver runs every combination. The GUI creates the input directly from these fields.

If a native CEA executable is packaged with the app, it is available as the default. Choose another executable with **Browse** or supply a different CEA data directory if needed. Set **New output directory**, or leave it blank to create a fresh run in the system temporary directory. After the run, **View CEA output** displays the first case's raw report (or its log if a report is unavailable), and **Open last run** opens the directory with the saved deck and all solver files. Native status remains review-required.

## Custom reactant databases

Provide a complete CEA fixed-width `thermo.inp` containing the desired reactants and product species. Preserve CEA record widths and section terminators. Use a matching `trans.inp` (for example, the standard transport data when appropriate). From the repository root, with CMake 3.21 or newer:

```sh
cmake -DCEA_EXECUTABLE=dist/cea/bin/cea \
  -DTHERMO_INPUT=/path/to/thermo.inp \
  -DTRANSPORT_INPUT=cea-3.3.4/data/trans.inp \
  -DOUTPUT_DIR=lab-data -P tools/Build_Custom_Database.cmake
```

The new directory contains the source inputs, compiled libraries, compiler diagnostics and SHA-256 checksums. Pass it as `DATA_DIR` on the command line or select it in the GUI's CEA data field. Use the CEA build that compiled the databases when running cases. For structured TP input, use the database species name in each `species` entry. Compilation checks the file format. Verify the thermodynamic data and the intended product set before using a new database for lab work.

## CLI example (Linux paths; Windows use .exe)

```
dist/arrcea_batch preview examples/api_batch.csv
dist/arrcea_batch run-api examples/api_batch.csv dist/cea/bin/arrcea_api_worker run_api dist/cea/data 60
dist/arrcea_batch run examples/batch.csv dist/cea/bin/cea run_native dist/cea/data 60
```

All run directories must be new, with existing parent. CLI exits 0 on process-level native success or checked API success; 2 for one or more failed cases; 1 for configuration/application errors. Ctrl+C and GUI Cancel request cancellation. The two backends run as independent child processes with per-case timeout. No direct CEA linking into GPL app.

## Batch manifest and output

CSV/TSV/semicolon UTF-8 manifest, optional BOM, exact column names in any order: `case_id,deck_file,parameter,start,stop,step`. `case_id,deck_file` required; the four scan columns all supplied or all blank. Paths resolve against manifest or GUI base directory. In a numeric sweep, the exact token `{{VALUE}}` in a deck is replaced with expanded numeric values. Parameter label is metadata only. IDs ASCII and case-insensitively unique. Maximum 10,000 cases. Preview checks the manifest and template mechanics. The selected backend validates input on run. Excel clipboard paste replaces manifest text. Select correct backend before running; typed decks and native decks cannot be interchanged.

Every job retains `case.inp`, `process.log`, and (if created) `case.out`. Native CLI keeps only process status and raw output. C API success writes per-case `properties.csv`/`species.csv`, plus consolidated run-level `results.csv` and `species.csv` (no failed case properties). Both species CSVs include mass and mole fractions. Properties include the mode, energy, Gibbs energy, equilibrium and frozen heat capacities, molar masses, and optional transport results. An older worker that supplies mass fractions only leaves the aggregate mole fraction cells empty. `case_status.csv` records each case, elapsed time, exit code and diagnosis. `run_info.csv` records backend, executable/data directory and app version; database hashes are not tracked automatically yet. API result `CONVERGED` means CEA convergence flag and described basic checks passed; `NUMERICAL_REVIEW_REQUIRED` means solve/closure check failed; `INVALID_INPUT` is an input format or validation failure; `PROCESS_ERROR` includes library errors, unrecognized database names and invalid completion marker; `TIMEOUT`, `CANCELLED`, `NO_OUTPUT` remain. A native output is never promoted to API success.

## Validation and limits

On Linux, the real CEA tests cover all six structured equilibrium modes with Ar and Ar/He, and compare ideal-gas reference values where applicable. All 14 upstream legacy examples produced raw output through the native batch route. The upstream numerical comparison also reported 14/14 passing against the bundled solver. See [test results](docs/TEST_RESULTS.md) for coverage and remaining Windows checks.

Structured rocket, shock and detonation inputs and result tables, solver derivatives, per-reactant thermodynamic overrides and the upstream language integrations are additional coverage beyond the structured equilibrium worker. CEA-format decks support the native CLI workflows today. The vendored CEA archive contains the upstream source for Python, MATLAB, Excel, C and Fortran integrations. The default arrCEA build installs the native CLI and C binding.

## Licenses and source provenance

See NOTICE.md and LICENSE. Upstream source ZIP includes NASA license and notice. Standalone `api_worker` is Apache-2.0 and independently linked to CEA; application is GPL-2.0-only and invokes it through files and an executable boundary. The shared input model is available under either license. Do not statically link or embed the Apache CEA API into the GPL-2.0-only app without resolving licensing. No NASA affiliation or endorsement.

## Reusable batch projects

Save the run configuration in a two-column CSV, for example `project.csv` in the repository root:

```csv
key,value
backend,api
manifest,examples/api_batch.csv
solver,dist/cea/bin/arrcea_api_worker
data,dist/cea/data
timeout_seconds,60
```

Run with `dist/arrcea_batch run-project project.csv new_run`. Project paths resolve relative to the project file. The new output directory resolves relative to the invoking shell. The manifest continues to resolve its deck paths relative to itself. For native runs set `backend,native` and point `solver` to the CEA CLI. On Windows include the executable's `.exe` suffix. The optional timeout defaults to 60 seconds.
