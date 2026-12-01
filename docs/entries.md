# Entries

An entry is something that is celebrated or remembered on one or more days of the year, for example
a saint with a feast day or a historical event. The `entries` of a project are files and
directories. A file must end in `.md` or `.yaml` (in lowercase, so not `.yml`). In a directory every
such file is read, in the byte order of the file names, and other files are skipped.

## Markdown files

A `.md` file is one entry. It starts with a YAML header between two lines of `---`. Everything after
the header is the description of the entry, as Markdown.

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

An invalid file is an error with the file and line, like an invalid project file, also if its
entries are ignored because of their `lang`.

## From C++

`load_entry_file()`, `load_entries()` and `load_entry_paths()` (`src/entry.h`) read a file, a directory
and a list of files and directories into `Entry`s with the `name`, `type`, `lang`, `description`,
`days` and the `file`. An item of `days` (`EntryDay`) has a `Day`, an optional `end` for a range, a
`title`, the weekdays it `apply_to` and the other annotations as `data`. `load_entries()` and
`load_entry_paths()` take the language to select as an optional second argument, compared exactly
(`de_de` is not `de_DE`). They throw `std::invalid_argument` for an invalid file and
`ConfigFileError` for one that cannot be read.

`YearCalendar::add_entry()` puts an entry on its days, see [Dates](dates.md#using-it-from-c).
