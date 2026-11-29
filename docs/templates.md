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
| `fasting` | The days with a fasting rule. | `fasting.html.inja` and `fasting.md.inja`: a table for each month. `fasting.ics.inja`: an iCalendar file (RFC 5545) with an all-day event for every day with a rule: the rule is its summary and the reason (the title, or the name of the entry) its description. |
| `calendar` | The days with entries, and every day of the year in month grids. | None of its own: the fasting templates work with it under conditions, and a template can make the pages itself, see [The calendar backend](#the-calendar-backend). |
| `events` | The days with entries. | `events.html.inja` and `events.md.inja`: the entries of each day, with their descriptions. `events.ics.inja`: an iCalendar file with an all-day event for every entry on a day. |

The descriptions of the entries are Markdown, and only the events templates show them.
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

## The fasting backend

The `fasting` annotation of an item of an entry's `days` is the fasting rule of its days (see
[Entries](entries.md#annotations)). A day with a rule gets:

| Name | Content |
|---|---|
| `fasting` | The value of the annotation. If more items on a day have one, the last one wins. A value that is not text is given as JSON. |
| `label` | The title of that item, or the name of its entry without a title. |

The data of a template are `year`, `offset_days`, `pascha` (`YYYY-MM-DD`), `ui` (the texts of the
[language](language.md): `ui.date` and so on), `days` (the days with a rule, in order) and `months`
(the months that have a day with a rule, each with `number`, `name` and its `days`).

## The events backend

The data are the same, but the days are the ones with entries, and a day has the list `entries`.
Every entry of the calendar is in it: to show only some, use the `filter` of the output (see
[Configuration](configuration.md#the-project-file)). An entry has:

| Name | Content |
|---|---|
| `name` | The name of the entry. |
| `type` | The type of the entry, empty without one. |
| `title` | The title of the item that is on the day, empty without one. |
| `summary` | The name, and the title after it if there is one: `Nicholas: Feast day`. |
| `description` | The text after the header of a `.md` entry, which is Markdown. |
| `data` | The annotations of the item, as a map. |
| `fields` | All fields of the header of the entry (but `days`), as a map: `e.fields.rank`. |

## The calendar backend

The data are `year`, `offset_days`, `pascha`, `ui`, `days` and `months`, as in the
[events backend](#the-events-backend): `days` are the days with entries, and each of the 12 months has
`number`, `name` and `days`, its days with entries. A month without any has an empty `days`. Every
entry of the calendar counts, so use the `filter` of the output to select the entries (see
[Configuration](configuration.md#the-project-file)). It matches the fields of the header of an entry,
not the annotations of its days.

A day has:

| Name | Content |
|---|---|
| `entries` | The list of the events backend, empty if nothing is on the day. |
| `data` | The annotations of all items on the day in one map. A later item replaces the value of a key as a whole. Values keep their type: a list stays a list. |
| `fasting`, `label` | As in the [fasting backend](#the-fasting-backend), only on a day with a rule. |

To test for a rule, use `existsIn(day, "fasting")`, or `existsIn(day.data, "fasting")` for any other
annotation: `day.data.fasting` is an error on a day without one.

Every month also has `weeks`, the month as a grid: a list of weeks, Monday first, each a list of 7
cells. A cell is a day, with or without entries, or `null` before the 1st and after the last day. A
calendar page is a loop over the weeks and one over their cells, where `%% if cell` tells the days from
the padding. A cell with entries is the same day as in `days`.

The shipped fasting templates work with this backend if all days of the selected entries have a rule,
for example with a `filter` on a `type` that only fasting entries have. `fasting.ics.inja` then gives the
same output as with the `fasting` backend. `fasting.md.inja` and `fasting.html.inja` also show a
heading and an empty table for each month without days.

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

## Syntax

The inja built-ins are available (`for`, `if`, `length`, `upper`, ...), see its documentation. The
program adds:

- **`escape_markdown(text)`** puts a backslash before every character that has a meaning in
  Markdown, and turns newlines into `<br>`. Use it for anything that is not controlled by the
  template, which is the names and the language texts. The `description` of an entry is Markdown
  itself, and is meant to be written as it is.
- **`escape_html(text)`** escapes `&`, `<`, `>` and both quotes, and turns newlines into `<br>`. Use
  it for the data and the language texts.
- **`escape_ics(text)`** escapes `\`, `;`, `,` and newlines for an iCalendar text value.
- **`fold(text, octets)`** folds the lines of the text that are longer than `octets`: the rest goes
  on the next line, after a space, as iCalendar wants it (75 octets), and a multi-byte character is
  not split. Fold a whole line, after it is escaped: `{{ fold("SUMMARY:" + escape_ics(e.summary), 75) }}`.
  The line ends stay the ones of the text, and `line_mode` changes them afterwards.
- **Line statements** start with `%%` and are the best way to write a `for` or an `if`: the line
  leaves no empty line behind. Inja's default, `##`, would be a Markdown heading.
- **Whitespace:** a block (`{% ... %}`) that is alone on its line leaves no empty line behind, and
  one at the end of a line takes the line break with it.

An example that lists the entries of each day:

```
%% for day in days
%% for e in day.entries
- {{ day.date }} ({{ escape_markdown(day.weekday_name) }}): {{ escape_markdown(e.summary) }}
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
