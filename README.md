# byzantine-cal

Orthodox fasting calendar and church year tool. It reads entries (fasting rules, saints, events)
with their dates, and generates the fasting calendar and an overview of the entries of a year, as HTML,
Markdown or iCalendar, with templates.

## Build

Requires CMake >= 3.24 and a C++20 compiler. The dependencies (yaml-cpp, spdlog, docopt.cpp,
nlohmann_json, inja) are resolved by `cmake/Find<lib>.cmake`: an installed copy is used if found,
otherwise it is fetched with FetchContent.

Installed libraries of these versions **or newer** are accepted. If none is found, exactly these
versions are fetched. They are the ones shipped in Ubuntu 24.04 LTS (`libyaml-cpp-dev`,
`libspdlog-dev`, `libdocopt-dev`, `nlohmann-json3-dev`), except for inja, which Ubuntu does not
package:

| Library | Version |
|---|---|
| yaml-cpp | 0.8.0 |
| spdlog | 1.12.0 |
| docopt.cpp | 0.6.3 |
| nlohmann_json | 3.11.3 |
| inja | 3.4.0 |

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build
```

## Install

```bash
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr/local   # the default prefix
cmake --build build -j
cmake --install build
```

The program goes to `<prefix>/bin`. The templates in `tpl/` and the language files in `lang/` go to
`<prefix>/lib/byzantine-cal`, and an example configuration to `<prefix>/share/doc/byzantine-cal`.
Publishing a GitHub release tagged `v#.#.#` builds and uploads `linux-amd64` and `linux-arm64`
archives (extract with `tar -C /usr/local -xzf`). They are built on Ubuntu 24.04 and link the
libraries dynamically, so install them first:

```bash
sudo apt-get install libyaml-cpp0.8 libspdlog1.12 libdocopt0
```

`--version` shows `v#.#.#-<git short hash>`. Without `-DBCAL_VERSION=...` the version is `v` plus
the one of `project()`.
The program needs a project file, see [Configuration](docs/configuration.md).

## Run

```bash
byzantine-cal [options] <project_file>
```

The project file names the entries and the outputs to generate, and where the templates and the
language files are, see [Configuration](docs/configuration.md). Without `--year` the project file
and its entries are only checked. With `--year` the outputs of the project are generated for that year,
into the current directory or the one given by `--output-dir`.

```bash
byzantine-cal project.yaml                                   # check the project
byzantine-cal --year=2026 project.yaml
byzantine-cal --year=2026 --old project.yaml                 # old calendar: 25.12. -> 7 January
byzantine-cal --year=2026 --output-dir=out project.yaml
byzantine-cal --year=2026 --lang=de_DE project.yaml          # German names and entries
byzantine-cal --year=2026 --range=01.12..07.12 project.yaml  # only the days of a range
```

| Option | |
|---|---|
| `-h`, `--help`, `--version` | Show the help, or the version. |
| `-v`, `-q` | Show debug output, or only errors (not both). |
| `-y`, `--year=<year>` | Generate the outputs of this year. |
| `--old` | The dates are in the old (Julian) calendar: shift the fixed dates by 13 days, except the ones with `!`. Needs `--year`. |
| `-r`, `--range=<range>` | Only the days of this range get entries, see [Dates](docs/dates.md#limiting-a-run-to-a-range). Needs `--year`. |
| `-D NAME=value` | Define a constant for the templates, see [Templates](docs/templates.md#constants-from-the-command-line). Can be repeated. Needs `--year`. |
| `--allow-run` | Run the `postprocess` commands of the outputs, see [Configuration](docs/configuration.md#postprocessing). Needs `--year`. |
| `-o`, `--output-dir=<dir>` | The directory of the generated files, by default the current one. Needs `--year`. |
| `-l`, `--lang=<language>` | The language, overriding the project file. Needs `--year`. |

Without installing, run it from the build directory with a project file that points at the sources,
see [Running without installing](docs/configuration.md#running-without-installing).

Exit status: `0` success, `1` the project or an entry is invalid, a template fails or a `postprocess` command fails (errors are
logged to stderr, with line numbers), `2` a file cannot be read (also a directory) or written, or no
template or language file is found, `3` wrong command line.

## Documentation

- [Dates and date ranges](docs/dates.md): the syntax, and how a year is generated
- [Configuration](docs/configuration.md): the project file
- [Templates](docs/templates.md): the backends, the templates and the data they get
- [Languages](docs/language.md): language files and fallbacks
- [Entries](docs/entries.md): the files that describe saints, events and their days
