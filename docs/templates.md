# Templates

A template is an HTML file. Each card picks one in its **TEMPLATE** field: empty = `index.html`, a plain name (e.g. `minimal`) is looked up in the templates folder, a full path is used as is.

Built-in: `standard`, `minimal`, `display`, `board`, `badge`. Open the folder with *Settings › Templates › Open templates folder*; *New template from index.html* gives you a copy to edit.

## Tokens

These placeholders are replaced when the card is written:

| Token | Value |
|---|---|
| `{{feld:NAME}}` | Value of the card row named `NAME` (`{{feld:title}}` → row `--title`), independent of position; empty if missing |
| `{{zeile-N}}` (N = 1…8) | Value of row N |
| `{{zeile1}}` … `{{zeile3}}` | First three rows (older templates) |
| `{{zeile-count}}` | Number of rows |
| `{{text_color}}`, `{{box_color}}` | Colors as `rgba(...)` |
| `{{corner_a}}`, `{{corner_b}}` | Corner colors as `rgba(...)` |
| `{{text_opacity}}`, `{{box_opacity}}` | Opacity (0…255) |
| `{{corner_op_a}}`, `{{corner_op_b}}` | Corner opacity (0…255) |
| `{{rainbow}}`, `{{show_anim}}`, `{{clear}}` | `"1"` or `"0"` |
| `{{anim_src}}` | Animation source (data URI, `file://` or URL) |
| `{{anim_scale}}`, `{{anim_x}}`, `{{anim_y}}` | Animation size and offset |
| `{{box_x}}`, `{{box_y}}`, `{{box_scale}}` | Box offset (px) and scale |
| `{{card_id}}` | Card ID, e.g. `box1` |

Row values are also available as CSS variables with the row name, e.g. `var(--title)`.

## CSS variables

Set these per card under **GENERAL CSS RULES**. Templates may use only some of them.

| Group | Variables |
|---|---|
| Layout | `--tb-radius`, `--tb-padding`, `--tb-padding-top`, `--tb-padding-left`, `--tb-gap`, `--tb-min-width`, `--tb-max-width`, `--tb-text-align`, `--tb-corner-size` |
| Fonts | `--tb-font-family`, `--tb-font-first`, `--tb-font-first-weight`, `--tb-font-rest`, `--tb-font-rest-weight` |
| Color | `--tb-color-text`, `--tb-color-box`, `--tb-corner-color-a`, `--tb-corner-color-b`, `--tb-text-opacity`, `--tb-box-opacity`, `--tb-corner-opacity-a`, `--tb-corner-opacity-b`, `--tb-rainbow` |
| Animation | `--show-anim`, `--anim-file`, `--anim-scale`, `--anim-x`, `--anim-y` |
| Position | `--box-x`, `--box-y`, `--box-scale` |

Bundled animations: `sparkle.webp` and `pulse.webp` (set `--anim-file` to the name), or any file or URL via the rule's file picker.
