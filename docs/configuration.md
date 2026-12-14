# Configuration

byzantine-cal is given a project file, which is also its configuration. It tells the program where
to find templates and language files, which language to use, where the entries are, and what to
generate.

## The project file

A YAML file with these options. All of them are optional, but a language, the directories that
hold its language file and the templates, and some entries and outputs are needed to generate
something.

```yaml
template_dir:          # directories to look for templates, in this order
  - /usr/share/tpl     # an absolute name, or
  - tpl                # a name relative to the directory of this file
lang_dir: [lang]       # directories to look for language files, the same way
language: de_DE        # the language: the file de_DE.yaml in a lang_dir
entries:               # files and directories with entries
  - entries
  - fasting.yaml
vars:                  # free values for the templates: cfg.vars.base_url
  base_url: https://example.org
outputs:               # what to generate
  - {backend: calendar, template: fasting.html.inja}
  - {backend: events, template: events.ics.inja, file: events-$year.ics, line_mode: crlf}
```

| Option | Meaning |
|---|---|
| `template_dir` | A list of directories to look for templates, see [Templates](templates.md). |
| `lang_dir` | A list of directories to look for language files, see [Languages](language.md). |
| `language` | The language to use. `--lang=<language>` overrides it. |
| `entries` | A list of files and directories with [entries](entries.md), in this order. |
| `postprocess` | A shell command that runs once after all outputs, see [Postprocessing](#postprocessing). |
| `vars` | A map of free values for the templates, e.g. `base_url: https://example.org`. They are in `cfg.vars`, see [Templates](templates.md#the-project-file-cfg). |
| `outputs` | A list of outputs. `backend` and `template` are required text, see [Templates](templates.md#backends-and-templates). `file` is the name of the output file in the output directory (`--output-dir`), the name of the template without `.inja` when it is left out. `filter` limits the entries of the output, see below. `postprocess` processes the file, see [Postprocessing](#postprocessing). `line_mode` (`preserve`, `crlf` or `lf`) changes the line ends of the text, see [Templates](templates.md#line-ends). `$year` and `$lang` in it are replaced by the year and the language of the run, and `$$` is a `$`. It must be a name inside the directory (no absolute name, no `..`), and may name a subdirectory, which is created. |

`sort` (`entries`, the default, or `date`) is only for the `files` backend: `date` orders its files by the
first day of the year that one of their entries is on, in the calendar of the run (with `--old` the dates
are shifted, with `--range` only the days of the range count), see [Templates](templates.md#the-files-backend).

The `filter` of an output is a map of fields of the header of an entry and the values they must
have. An entry is in the output if every field of the filter is in its header, with one of the values
(a value, or a list of values). A field with texts for several languages has the one of the language
of the run (see [Languages](entries.md#languages)). The values are compared as text, exactly: `True` is not `true`,
and `1.0` is not `1`. An entry that does not have the field is not in the output (also with `lang`,
although an entry without `lang` is used for every language when the language of a run selects
the entries), and neither is one whose field is empty or a map. A field that is a list matches if
one of its items does. Without a filter every entry is in the output, so no entry type is special: rules for fasting can be in the
entry of a saint, if you like.

```yaml
outputs:
  - {backend: events, template: events.md.inja, filter: {type: [saint, event]}}
  - {backend: events, template: events.md.inja, file: great.md, filter: {rank: great}}
```

Names in `template_dir`, `lang_dir` and `entries` are either absolute, or relative to the directory of
the project file, as it was given (a symlink is not followed). The first directory that has the
file wins.

Unknown options, an option that is set twice, a value of the wrong type and a file with several
YAML documents are errors. They are reported with the file and the line.

## Postprocessing

An output can have a command that processes its file, for example the script of the `files` backend:

```yaml
outputs:
  - {backend: files, template: pages.sh.inja, file: pages.sh, postprocess: 'sh {file}'}
```

`postprocess` is a shell command (`sh -c`) that runs in the project directory after the file is written. `{file}`
in it is the path of the file and `{dir}` the directory of the file, both absolute and quoted for the shell:
write them without quotes of your own. The output of the command goes to the terminal, as it
is. A command that fails makes the exit status 1. The file stays: to get rid of the generated files, delete the output
directory afterwards. The commands run in the order of the outputs, each one right after its own file is written.

The project file can have a `postprocess` of its own, which runs once, after all outputs are written and
their commands have run, for a result that needs several outputs, such as a booklet made of two files. It needs `--allow-run` as well:

```yaml
postprocess: 'pandoc {dir}/saints.md {dir}/fasting.md -o {dir}/booklet.pdf'
```

`{dir}` in it is the output directory (`--output-dir`), and `{file}` is not replaced. It does not run if
a file could not be written or a command of an output failed. If it fails, the exit status is 1.

The commands run only with `--allow-run`: a project file can then run anything, so use it for projects
you trust. Without it they are skipped with a warning, and the files are written as usual.

## The example configuration

`config/example.yaml` is installed to `<prefix>/share/doc/byzantine-cal/example.yaml`. It names the
templates and the language files that are installed under `<prefix>/lib/byzantine-cal`, so copy it
and change the names if the prefix is not `/usr/local`, then add the entries of your project:

```yaml
template_dir:
  - /usr/local/lib/byzantine-cal/tpl
lang_dir:
  - /usr/local/lib/byzantine-cal/lang
language: en_US
entries: [entries]
outputs:
  - {backend: calendar, template: fasting.html.inja}
  - {backend: events, template: events.md.inja}
```

To use other templates or languages, list your own directory first:

```yaml
template_dir:
  - my-templates
  - /usr/local/lib/byzantine-cal/tpl
```

There is no configuration that is built into the program: the project file is its argument.

## Checking

Without `--year` the program checks the project file and loads its entries, and it checks what
does not depend on the year: the backend of the outputs, the templates and their file names (a
name with `$year` or `$lang` is not compared with the others). A missing `language` is only an
error when the outputs are generated, and the language files are only needed then.

## Errors

A project file that cannot be read, a template, language or entry file that is not found, and an
invalid project are errors, see the exit status in the [README](../README.md#run). So is a missing
`language` when generating, if neither the project file nor `--lang` sets one, and an output with an unknown
backend, a template that is not found, or a file name that another output also has.

## Running without installing

To run the program from the build directory, point the project file at the sources:

```yaml
template_dir: [/path/to/byzantine-cal/tpl]
lang_dir: [/path/to/byzantine-cal/lang]
language: en_US
```

## From C++

`ByzantineCalConfig` (`src/byzantine_cal_config.h`) reads the file. `entry_paths()` and `outputs()`
(a list of `OutputSpec`) hold the entries and outputs. `find_template()` and `find_language_file()`
return the path of a file, ready to use, or throw `ConfigFileError`. `ConfigFileError` is a
`ConfigError`, and the messages of both name the file and the line.

```cpp
bcal::ByzantineCalConfig config("project.yaml");
auto template_path = config.find_template("events.md.inja");
```
