# Entries

An entry is something that is celebrated or remembered on one or more days of the year, for example
a saint with a feast day or a historical event. The `entries` of a project are files and
directories. A file must end in `.md` or `.yaml` (in lowercase, so not `.yml`). In a directory every
such file is read, in the byte order of the file names, and other files are skipped.

## Markdown files

A `.md` file is one entry. It starts with a YAML header between two lines of `---`. Everything after
the header is the text of the entry, as Markdown. It is not kept in memory: a template reads it with
`read_file_content()`, see [Templates](templates.md#syntax).

```
---
name: Nicholas of Myra
type: saint
lang: en_US
days:
  - "06.12": Feast day
    "p+7": Translation of the relics
  - "09.05"
---

Bishop of Myra in Lycia, ...
```

## YAML files

A `.yaml` file has one entry for each YAML document in it, separated by `---`. The entries have the
same fields as the header above and no description. An empty document, for example after a last
`---`, is skipped, and so is an empty file.

```
name: Council of Nicaea
type: event
days: ["20.05"]
---
name: Council of Constantinople
type: event
days: ["09.07"]
```

## The fields

- **`name`** is required text. Other fields are kept as they are (text, lists and maps), they are
  in the data of the templates and can be used by the `filter` of an output.
- **`type`** is optional text, for example `saint` or `event`. It is not checked: it is one
  of the fields that a `filter` can use.
- **`lang`** is optional text, the language of the entry, for example `en_US` or `de_DE`. When the
  entries of one language are wanted, the entries with another `lang` are ignored. An entry without
  `lang` is used for every language. The value is compared as it is, `de_AT` is not `de_DE`.
- **`days`** is a list with at least one item. An item is a date, or a map of `date: value` (one or
  more pairs). The value is a title, the reason for the day, or a map of annotations, see below.
  The same date with two titles goes in two items. A day lists every item that is on it, so an
  entry with overlapping items is on that day more than once.
- **Dates** have the syntax of [dates](dates.md): `DD.MM` and Pascha-relative dates such
  as `p+7`. Put them in quotes. They are in the calendar that is chosen on the command line, so
  `--old` shifts them like the dates of the fasting rules, except dates with `!` (`03.10!`).
- **Ranges** such as `"20.05..25.05"` or `"p..p+7"` put the entry on every day from the first to the
  last, ends included, with the rules of the ranges in [dates](dates.md): they may
  cross New Year, a range with a date that does not exist in the year (`29.02`) has no days, and
  a Pascha-relative range must not end before it starts. `apply_to` limits a range to weekdays.

## Annotations

The value of a date in `days` can be a map of annotations of that day:

```
days:
  - "25.12": {title: Nativity, fasting: no_fish}
  - "p-48..p-1": {apply_to: mon..fri, fasting: no_meat}
  - "p-48..p-1":
      apply_to: sat,sun
      fasting: no_dairy
```

- **`title`** is the title of the day, like the plain string.
- **`apply_to`** limits the days of a range (or of a single date) to some weekdays, the weekdays of
  the dates as resolved in the chosen calendar, so after the shift of `--old`, or without it for a `!` date. It is one text: a range of
  weekdays such as `mon..fri` (it may wrap: `sat..mon`) or a list such as `wed,fri`, lowercase and
  not mixed. Without it a range applies to every day. In a one-line map (`{...}`) a comma ends a
  value, so a list needs quotes: `{apply_to: "sat,sun"}`. Without them `sun` would be an annotation
  without a value, which is an error.
- **`fasting`** is the fasting rule of the days, for example `no_meat`. The shipped fasting templates show
  the days that have one (see [Templates](templates.md#example-the-fasting-calendar)); it is not checked here.
- **Anything else** (`note`, ...) is data, and is kept as JSON in `EntryDay::data`:
  maps and lists stay maps and lists, and every other value is text (`1` is `"1"`). It is not checked
  here; what it means is for the output that uses it. An annotation needs a value.
  Where several items are on one day, a later item replaces an earlier value of the same key
  (`foo: baz` replaces `foo: bar`). A key with a `!` suffix is fixed: `foo!: bar` keeps `foo` at `bar`
  whatever other items say; templates see it as `foo`. In one item a key is either fixed or not, not
  both; with a language the `!` comes last: `foo.de_DE!`. If two items on a day fix the same key,
  the calendar backend stops with an error that names both places.

## Languages

An entry can have its texts for several languages. A key `<field>.<language>`, for example
`name.de_DE`, is the value of `<field>` for that language. With `--lang=de_DE` it replaces `name`,
and without it the plain `name` is used. It works for the fields of the header (`name`, `type`,
any other field) and for the annotations of a day (`title`, `note`, ...):

```yaml
name: Nicholas of Myra
name.de_DE: Nikolaus von Myra
type: saint
days:
  - "06.12": {title: Feast day, title.de_DE: Gedenktag}
  - "p-48..p-1": {fasting: no_oil, title: Great Lent, title.de_DE: Große Fastenzeit}
```

The dates and the rules are written once, so the calendars of all languages are the same: `days`,
`lang` and `apply_to` have no translations. The templates and the `filter` of an output see the
value of the language of the run.

The rule is simple: a key that ends with a dot and a language of the run (a name without a dot)
replaces the field before the dot. Any other key is a field as it is, so `name.fr_FR` is a field of
its own in a run for `de_DE`, and without a language (checking) nothing is replaced. A template reaches
such a field with `e.fields["name.fr_FR"]`, and the shipped fasting templates do not see
`fasting.fr_FR` in another run.

A run has a chain of languages, compared exactly: its own language, then the `fallback:` of its
[language file](language.md#fallbacks), then the fallback of that one, and so on. For each field the
nearest language that has a key for it wins. With `--lang=de_AT` (which falls back to `de_DE`),
`name.de_AT` is used if there is one, else `name.de_DE`, else `name`. A `!` (see
[Annotations](#annotations)) belongs to the key that wins: a nearer `foo.de_AT` replaces a
`foo.de_DE!`, and the result is not fixed. Only the keys of the header and the
annotations of a day are looked at, not the keys inside a value. An annotation that is only a text
(`"06.12": Feast day`) is the title, and has no translation: use `{title: ..., title.de_DE: ...}`.
`name` is required and is the text for the languages without one.

The text after the header of a `.md` entry is the same for every language. `lang` still selects an
entry that exists in one language only. It is compared with the language of the run itself, not
with its fallbacks.

An invalid file is an error with the file and line, like an invalid project file, also if its
entries are ignored because of their `lang`. The text of another language is only checked when that
language is generated.

## From C++

`load_entry_file()`, `load_entries()` and `load_entry_paths()` (`src/entry.h`) read a file, a directory
and a list of files and directories into `Entry`s with the `name`, `type`, `lang`,
`days` and the `file`. An item of `days` (`EntryDay`) has a `Day`, an optional `end` for a range, a
`title`, the weekdays it `apply_to` and the other annotations as `data`. The three functions take the
language as an optional last argument, compared exactly (`de_de` is not `de_DE`): the texts of that
language are used, see [Languages](#languages), and `load_entries()` and `load_entry_paths()` leave
out the entries of another `lang`. They throw `std::invalid_argument` for an invalid file and
`ConfigFileError` for one that cannot be read.

`YearCalendar::add_entry()` puts an entry on its days, see [Dates](dates.md#using-it-from-c).
