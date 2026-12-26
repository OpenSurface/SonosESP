---
title: Translate SonosESP
description: How to add a language to the SonosESP panel, or correct a translation. No programming needed.
---

# Translate SonosESP

The panel's menus come in English, Danish, Dutch, French and German. You can add
another language or correct a text without writing any code: each language is one
text file in the
[translations folder](https://github.com/OpenSurface/SonosESP/tree/main/translations)
on GitHub.

The first four translations have not all been checked by native speakers, so
corrections are very welcome.

## Correct a text

1. Open the file for your language, such as
   [da.json](https://github.com/OpenSurface/SonosESP/blob/main/translations/da.json)
   for Danish.
2. Click the pencil (**Edit this file**). GitHub makes your own copy if you need one.
3. Change the text on the **right** side of the line.
4. Click **Commit changes** and follow the steps to open a pull request.

Not used to GitHub? Fill in the
[translation form](https://github.com/OpenSurface/SonosESP/issues/new?template=translation.yml)
instead, and someone will make the change for you.

## Add a language

1. Copy [en.json](https://github.com/OpenSurface/SonosESP/blob/main/translations/en.json)
   to a new file in the same folder, named after the
   [two-letter language code](https://en.wikipedia.org/wiki/List_of_ISO_639_language_codes):
   `sv.json` for Swedish, `it.json` for Italian.
2. On the first line, put the language's own name: `"language": "Svenska"`.
3. Translate the **right** side of each line. Leave the left side in English,
   because the panel uses it to find the text.
4. Open a pull request.

```json
{
  "language": "Svenska",
  "Settings: sections and buttons": {
    "Settings": "Inställningar",
    "Clock": "Klocka"
  }
}
```

The build finds the file by itself and adds the language to **Settings → System →
Language**. You do not have to finish it in one go: a text you leave in English
shows in English.

## Four rules

- **Keep `%s` and `%d`, in the same order.** The panel puts a name or a number
  there: `"%d min"` becomes "30 min".
- **Keep `\n`.** It starts a new line or separates the choices of a setting.
- **Keep it short.** Many texts sit in a fixed space. The check tells you which
  ones are too long.
- **A word before `|` is a hint, not part of the text.** `"weather|Clear"` is a
  clear sky, so translate only "Clear".

## Check your file

Every pull request is checked automatically. The check lists each problem with
its file and line, such as a text that is too long or a missing `%s`. To run it
yourself, with Python installed:

```
python tools/i18n_check.py
```

## Which languages work?

The panel's fonts have Latin letters, including the accented ones used in
Swedish, Norwegian, Finnish, Icelandic, Polish, Czech, Slovak, Hungarian, Italian,
Spanish, Portuguese, Croatian, Slovenian, Romanian and Turkish.

Greek, Cyrillic, Vietnamese, Chinese, Japanese, Korean, Arabic and Hebrew need new
fonts first. If you would like one of these, please
[open a feature request](https://github.com/OpenSurface/SonosESP/issues/new?template=feature_request.md)
before you start translating.
