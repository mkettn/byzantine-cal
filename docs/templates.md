# Templates

The outputs are produced by *backends*. A backend turns the calendar of a year into data, and renders
it with a template. The templates use [inja](https://github.com/pantor/inja), a template engine
with a Jinja-like syntax.

## Backends and templates

An output of the [project file](configuration.md#the-project-file) names a backend and a template.
The backend builds the data, and the template, which is found through the `template_dir` option,
makes the text of any format of it. Without a `file` the output is written to the output directory
(`--output-dir`) under the name of the template without `.inja`.

| Backend | Data | Shipped templates |
|---|---|---|
| `calendar` | A calendar of the year: every day, in month grids, with its entries. | The fasting calendar as an example: `fasting.html.inja` and `fasting.md.inja`: a table for each month with days that have a fasting rule. `fasting.ics.inja`: an iCalendar file (RFC 5545) with an all-day event for every day with a rule: the rule is its summary and the reason (the title, or the name of the entry) its description. |
| `events` | The days with entries. | `events.html.inja` and `events.md.inja`: the entries of each day, with the text of their `.md` files. `events.ics.inja`: an iCalendar file with an all-day event for every entry on a day. |
| `files` | The files that the entries come from. | None: a template makes a script or a list of them, see [The files backend](#the-files-backend). |

The text of an entry file is Markdown, it is not kept in the data of the backends: the events templates read it
with `read_file_content()` (see [Syntax](#syntax)) for the `.md` files, so a `.yaml` entry has no text.
`events.md.inja` writes them as they are, `events.html.inja` escapes them and does not render the
Markdown, and `events.ics.inja` puts the text in the description of the event.

A template that uses data its backend does not have is an error. To change an output, copy its
template, edit the copy and put its directory first in `template_dir`.

## Line ends

The text of a template has the line ends of the template file. An output can change them with
`line_mode`: `preserve` (the default) leaves them as they are, `lf` and `crlf` make all line
ends that. The iCalendar template, for example, is meant for `crlf`:

```yaml
outputs:
  - {backend: events, template: events.ics.inja, line_mode: crlf}
```

## The events backend

The data are `year`, `offset_days`, `pascha` (`YYYY-MM-DD`), `ui` (the texts of the
[language](language.md): `ui.date` and so on), `days` (the days with entries, in order) and `months`
(the months that have such a day, each with `number`, `name` and its `days`). A day has the list `entries`.
Every entry of the calendar is in it: to show only some, use the `filter` of the output (see
[Configuration](configuration.md#the-project-file)). An entry has the following. What the program adds, and is
not a field of the entry file, starts with an underscore (`_file`):

| Name | Content |
|---|---|
| `name` | The name of the entry. |
| `type` | The type of the entry, empty without one. |
| `title` | The title of the item that is on the day, empty without one. |
| `data` | The annotations of the item, as a map. |
| `fields` | All fields of the header of the entry (but `days`), as a map: `e.fields.rank`. |
| `_file` | The file that the entry was read from, see below. The text of a `.md` file is `read_file_content(e._file.path)`. |

### The file of an entry

The `file` of an entry is known to the template, to link to other documents, for example to the page
that is made of the file: `[{{ e.name }}]({{ e._file.relative_directory }}/{{ e._file.stem }}.html)`. It is
the same in the calendar backend, and a file of the files backend has the same values:

| Name | Content |
|---|---|
| `path` | The absolute path of the file. |
| `directory`, `name` | The directory of the file, and its name: `a.md`. |
| `stem`, `extension` | The name without the extension, `a`, and the extension with its dot, `.md`. |
| `relative`, `relative_directory` | The path of the file relative to the directory of the project file, `entries/saints/a.md`, and the directory of it, `entries/saints` (`.` if the file is in the project directory). A file outside of it starts with `../`. |

The relative paths are relative to the project, not to the output: a link is only right if the output
is written at the same place, or the page is made in a folder with the same structure. Two entries of one
`.yaml` file, or `a.md` and `a.yaml`, have the same `stem`.

## The calendar backend

The calendar backend generates a calendar of the year: calendar pages, or a calendar file. It gives a
template every day of the year, with the entries that are on it. The data are `year`, `offset_days`,
`pascha`, `ui`, `days` and `months`.

`months` has all 12 months, or with `--range` only the months that have a day in the range (none, if
the range has no day in the year), so a template for part of a year can loop over `months` and use
`loop.index` for the position. Each month has `number`, `name`, `days` and `weeks`. `weeks` is the
month as a grid: a list of weeks, Monday first, each a list of 7 cells. A cell is a day, with or without entries,
or `null` before the 1st and after the last day. A calendar page is a loop over the weeks and one over
their cells, where `%% if cell` tells the days from the padding. `days` (in `months` and at the top)
lists the days that have entries, as in the [events backend](#the-events-backend). A cell with
entries is the same day as in `days`.

A day has:

| Name | Content |
|---|---|
| `entries` | The list of the events backend, empty if nothing is on the day. |
| `data` | The annotations of all items on the day in one map. A later item replaces the value of a key as a whole. A key that an item fixed with `!` is not replaced (see [Entries](entries.md)). Values keep their type: a list stays a list. |

Every entry of the calendar counts: use the `filter` of the output to select entries (see
[Configuration](configuration.md#the-project-file)). It matches the fields of the header of an entry,
not the annotations of its days.

The backend does not know what an annotation means, so any annotation is available as `day.data.<name>`
for the template to use. It is an error on a day without it: test with `existsIn(day.data, "name")`.

### Example: the fasting calendar

The fasting calendar is made with this backend and the `fasting.*.inja` templates. The `fasting`
annotation of an item (see [Entries](entries.md#annotations)) is the fasting rule of its days. The
templates take the rule of the last item on the day that has one (`day.data.fasting`, through `dump`),
and use the title of that item, or the name of its entry without a title, as the reason. They skip the
days without a rule and the months that have none, so a `filter` that leaves no entry with a rule gives
an empty fasting calendar.

## The files backend

The files backend lists the files that the entries come from, to generate something from the files:
a shell script that converts the Markdown files to HTML, a list of pages for a website, an index.
The entries are the ones of the output, so its `filter` selects the files (see
[Configuration](configuration.md#the-project-file)): a file is in the list if one of its entries
passes. The files do not depend on the days of the entries (except with `--range`, which leaves out the entries on none of its days), but the entries are the ones of the language
of the run (see [Entries](entries.md#the-fields): `lang`). Entry files of every kind are listed,
also `.yaml` ones: a template that converts Markdown tests `f.extension == ".md"`. Paths are not
resolved, so a directory that is listed twice through a symlink gives its files twice.

The data are `year`, `offset_days`, `pascha`, `ui` and `files`, the files in the order of the
entries, each one once. With `sort: date` in the output they
follow the calendar instead: a file is placed by the first day of the year that one of its entries is
on (the days of the run, so after `--old` and within `--range`), files whose entries are on no day
come last, and files with the same day keep the order of the entries. A file has:

| Name | Content |
|---|---|
| `path`, `directory`, `name`, `stem`, `extension`, `relative`, `relative_directory` | As the [`file` of an entry](#the-file-of-an-entry). A file outside of the project directory has a `relative` that starts with `../`: the script below would write next to the project for it, not into `site/`, so keep the entries inside the project. |
| `entry_name`, `title` | The `name` and the `title` of the first entry of the file (the title of the first item of its days; the `name` of a file is its file name), for a heading in a document made from the files: `{{ escape_markdown(f.entry_name) }}`. |
| `entries` | The entries of the file that pass the filter, each with `name`, `type`, `lang`, `fields`, `title` (the title of the first item of its days in the file) and `_days`: the days of the run that it is on, in calendar order (an item with a range gives a day for each day of it, and the list is empty for an entry that is on no day), each with its `date` and the `title` and `data` of that item. A `.md` file has one, a `.yaml` file one for each YAML document. |

A script with a file name needs `escape_sh()`: it puts the text in single quotes, which is safe
for any name. A name can start with `-`, so use `path` (it starts with `/`) or put `--` before it. This
script mirrors the folders of the project in `site/`, which can be browsed as a website:

```
#!/bin/sh
%% for f in files
mkdir -p -- {{ escape_sh("site/" + f.relative_directory) }}
pandoc {{ escape_sh(f.path) }} -o {{ escape_sh("site/" + f.relative_directory + "/" + f.stem + ".html") }}
%% endfor
```

The name of the converted file is the stem of the file, so `a.md` and `a.yaml` in one directory give
the same `a.html`: select the files with the `filter`, or test `f.extension == ".md"`.

## Days

Every day has:

| Name | Content |
|---|---|
| `date` | `YYYY-MM-DD`. |
| `date_basic` | `YYYYMMDD`. |
| `year`, `month`, `day` | The parts of the date, as numbers. |
| `weekday` | 1 (Monday) to 7 (Sunday). |
| `weekday_name` | The name of the weekday in the language. |

`months[].name` is the name of the month in the language. All dates are Gregorian.

## The project file: `cfg`

Every template has the variable `cfg`: the values of the project file as a map, in all backends.
Names like `template_dir` are not resolved, so `cfg.template_dir.0` is `tpl`. Plain `true`, `false`,
integers and decimals (`1.10` is 1.1) are booleans and numbers, everything else is text; quote a
value to keep it text. For your own values the project file has the map `vars`:

```yaml
vars:
  base_url: https://example.org/cal
```

```
<a href="{{ cfg.vars.base_url }}/{{ year }}.html">{{ year }}</a>
{{ dump(cfg) }}
```

## Constants from the command line

`-D NAME=value` (repeatable, `-DNAME=value` works too) defines a top-level name for the templates of all
backends, next to `year` and `ui`: `-D BASE_URL=https://example.org/` makes `{{ BASE_URL }}` available.
A value that is `true`, `false`, an integer or a decimal is a bool or a number, anything else is text, as
in `cfg`. It is for what differs from run to run, such as a URL in CI, while `vars` of the project file
is for what belongs to the project.

The name has letters, digits and `_` and does not start with a digit, and it is given once. A name that the data of an
output's backend uses (`year`, `ui`, `cfg`, `days`, `months`, `files`, ...) is an error when that output is generated. A template that uses a constant that is not given
fails like for any missing data, so an optional one is tested with `exists("NAME")`.

## Syntax

The inja built-ins are available (`for`, `if`, `length`, `upper`, ...), see its documentation. The
program adds the following:

- **`escape_markdown(text)`** puts a backslash before every character that has a meaning in
  Markdown, and turns newlines into `<br>`. Use it for anything that is not controlled by the
  template, which is the names and the language texts. The text of an entry file is Markdown
  itself, and is meant to be written as it is.
- **`escape_html(text)`** escapes `&`, `<`, `>` and both quotes, and turns newlines into `<br>`. Use
  it for the data and the language texts.
- **`escape_ics(text)`** escapes `\`, `;`, `,` and newlines for an iCalendar text value.
- **`escape_sh(text)`** makes the text one word of a shell script: it is put in single quotes, and a
  quote in it is written as `'\''`.
- **`dump(value)`** turns structured data, such as a list or a map, into text (JSON), for the
  functions above, which need text. Text stays as it is: `{{ escape_ics(dump(day.data.fasting)) }}`.
- **`read_file_content(path)`** is the text of a file, read when the template runs, so the text of the entries
  is not kept in memory. For a `.md` file the header (the YAML between two lines of `---`) and the
  blank lines around the text are left out, so it is the text of an entry: `{{ read_file_content(e._file.path) }}`,
  `e._file` being the [file of an entry](#the-file-of-an-entry), or `f.path` for a file of the [files backend](#the-files-backend). Other files are read as they
  are. A file that cannot be read is an error (exit status 2).
  `read_file_content(path, shift)` moves the Markdown headings (`# Title`) down by `shift` levels, so the text
  fits under the heading of the entry: `read_file_content(f.path, 1)` makes `#` a `##`. A heading stays
  between level 1 and 6 (a negative `shift` moves them up), and lines in a fenced code block or in an indented
  one are left alone. Headings that are underlined (`Title` and `=====`) are not moved. The shift is a
  whole number, else it is an error.
- **`fold(text, octets)`** folds the lines of the text that are longer than `octets`: the rest goes
  on the next line, after a space, as iCalendar wants it (75 octets), and a multi-byte character is
  not split. Fold a whole line, after it is escaped: `{{ fold("SUMMARY:" + escape_ics(e.name), 75) }}`.
  The line ends stay the ones of the text, and `line_mode` changes them afterwards.
- **`floor(number)`** is the integer below a number. Inja's `/` is a division with decimals and its `int()`
  does not accept numbers, so `floor(i / 2)` is the way to place item `i` in a grid of 2 columns: `floor(7 / 2)`
  is 3, `floor(-0.5)` is -1. Text is an error, and so is a number beyond 9e18.
- **Line statements** start with `%%` and are the best way to write a `for` or an `if`: the line
  leaves no empty line behind. Inja's default, `##`, would be a Markdown heading.
- **`include`** puts another file in a template, for example a navigation bar that is shared by
  several pages: `{% include "nav.html.inja" %}`. The name is looked up like the name of a template:
  in the directories of `template_dir`, in order, relative to the project file, so it works from any
  working directory, and a directory that is listed first can replace a file of a later one. An
  included file can include another. The name is a name inside a `template_dir`: no absolute path and
  no `..`. The names of nested includes are looked up the same way, from the directories of `template_dir`,
  not relative to the including file. The included file has the same data and the same functions.
  A file that is not found is an error like a missing template.
- **Whitespace:** a block (`{% ... %}`) that is alone on its line leaves no empty line behind, and
  one at the end of a line takes the line break with it.
  Spaces and tabs before a block at the start of a line are removed as well.
- **`loop.index`** in a `for` is **0-based**: 0 for the first item. `loop.index1` is 1-based.

An example that lists the entries of each day:

```
%% for day in days
%% for e in day.entries
- {{ day.date }} ({{ escape_markdown(day.weekday_name) }}): {{ escape_markdown(e.name) }}
%% endfor
%% endfor
```

A template that cannot be read, is invalid, or fails when it is rendered (an unknown variable, a wrong
argument) is an error, see the exit status in the [README](../README.md#run).

## From C++

A backend (`src/backend.h`) turns a `YearCalendar` and a `Language` into the JSON of the template with
`model()`. `find_backend()` gets one by its name (`ConfigError` for an unknown one), and `generate()`
renders the text of a template with the model of a backend (`TemplateError` if the template fails):

```cpp
const bcal::Backend& backend = bcal::find_backend("events");
std::string text = bcal::generate(backend, bcal::read_template(path), calendar, language);
text = bcal::apply_line_mode(text, "crlf");
```

`read_template()` (`src/template_backend.h`) reads the template file (`TemplateFileError` if it
cannot), and `render_template()` renders a template text with any JSON. `apply_line_mode()` is the
`line_mode` of an output, and `fold_lines()` is the template function `fold`. A new backend is a class that
builds the model of the days it shows.
