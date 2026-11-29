# Templates

The outputs are produced by *backends*. A backend turns the calendar of a year into data, and renders
it with a template. The templates use [inja](https://github.com/pantor/inja), a template engine
with a Jinja-like syntax.

## Backends and formats

An output of the [project file](configuration.md#the-project-file) names a backend and a format. The
template is called `<backend>.<format>.inja` and is found through the `template_dir` option. Without
a `file` the output is written to the output directory (`--output-dir`) under the name of the
template without `.inja`. A backend supports only some formats:

| Backend | Formats | Output |
|---|---|---|
| `fasting` | `html` | `fasting.html`: the days with a fasting rule, in a table for each month. |
| `events` | `md`, `ics` | `events.md`: the entries of each day, with their descriptions. `events.ics`: an iCalendar file (RFC 5545) with an all-day event for every entry on a day. |

To change an output, copy its template, edit the copy and put its directory first in `template_dir`.
The `ics` output has CRLF line ends and lines of at most 75 octets: the program does that, so the
template does neither.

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
Entries of the type `fasting` are left out. An entry has:

| Name | Content |
|---|---|
| `name` | The name of the entry. |
| `type` | The type of the entry, empty without one. |
| `title` | The title of the item that is on the day, empty without one. |
| `summary` | The name, and the title after it if there is one: `Nicholas: Feast day`. |
| `description` | The text after the header of a `.md` entry, which is Markdown. |
| `data` | The annotations of the item, as a map. |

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
`model()`. `find_backend()` gets one by its name (`ConfigError` for an unknown one), `template_name()` gives
the name of its template, and `generate()` renders the text of a template with the model of a backend
(`ConfigError` if the backend does not support the format, `TemplateError` if the template fails):

```cpp
const bcal::Backend& backend = bcal::find_backend("events");
std::string text = bcal::generate(backend, "md", bcal::read_template(path), calendar, language);
```

`read_template()` (`src/template_backend.h`) reads the template file (`TemplateFileError` if it
cannot), and `render_template()` renders a template text with any JSON. A new backend is a class
that names the formats it supports and builds the model of the days it shows.
