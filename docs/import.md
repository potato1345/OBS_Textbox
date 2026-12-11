# Import

Click the import icon at the bottom of the dock. Every import shows a preview table first; double-click a cell to fix it. **Apply to cards** uses the table as shown.

## How data maps to cards

The card decides its layout, not the import:

- A column goes to the card row with the same name (`Title` → row `--title`; case, spaces and dashes are ignored).
- Other values fill the remaining rows in order. An empty value keeps its place.
- Extra values are added to the last row, separated by ` · `. Rows are never deleted or renamed; template and CSS rules stay as they are.
- If there are not enough cards, new ones are added. They copy the last card (row names, template, CSS rules).
- **From card** picks the card for the first entry. **Clear remaining cards** empties the cards after the import.
- **Undo** reverts a whole import, including new cards.

To import into a different layout, set up one card the way you want (or load a quick profile) and import.

## From file

CSV, TSV, XLSX, ZIP (first CSV inside), JSON, TXT/Markdown, PDF and DOCX.

- Tables: the first row is the header, every other row becomes a card.
- Text: blocks separated by empty lines.
- PDF/DOCX are converted to text with [MarkItDown](ai-import.md#markitdown), without AI.
- Form exports (first column `Timestamp`/`Zeitstempel`) show up as submissions, see [Forms](#forms).

## From link

Any `http://`, `https://` or `file:///` address with JSON, CSV/TSV, XLSX, ZIP or text (max. 20 MB, 100 cards). JSON may be a list at the root or in the first list field (`items`, `data`, …).

Share links are turned into download links:

| Service | Link you paste | What is fetched |
|---|---|---|
| Google Sheets | `…/spreadsheets/d/<id>/edit#gid=N` | CSV export of that sheet |
| Google Sheets (published) | `…/spreadsheets/d/e/<id>/pubhtml` | `pub?output=csv` |
| Google Docs | `…/document/d/<id>/edit` | text export |
| Google Drive | `drive.google.com/file/d/<id>/view` | file download |
| Dropbox | `dropbox.com/…?dl=0` | `dl=1` |
| OneDrive/SharePoint | `<org>.sharepoint.com/:x:/…` | `download=1` |
| GitHub | `github.com/<owner>/<repo>/blob/…` | `raw.githubusercontent.com/…` |
| Nextcloud/ownCloud | `…/s/<token>` | `…/s/<token>/download` |

If a link returns a web page instead of data, the status line says what to share.

**Access key file (optional)**: for services that need an API key. The file holds the key (or `NAME=value`); it is sent only over `https://` as `Authorization: Bearer …`. A line `Header-Name: value` (e.g. `X-API-Key: …`) is sent as is. Only the file path is saved.

## Forms

### Google Forms, the simple way

1. In Google Forms: **Responses → Link to Sheets**.
2. Share the sheet with **Anyone with the link: Viewer**.
3. Paste the sheet link under **From link** and click **Fetch**.

To keep the responses private, use the Apps Script in [`plugin/data/examples/google-apps-script-responses.gs`](../plugin/data/examples/google-apps-script-responses.gs). The link is then `<web app URL>?key=<secret>`.

*Advanced: Google Forms API (OAuth)* loads responses through the API. It needs your own Google Cloud project and an OAuth token file.

### How form responses become cards

Each submission appears under **Select submission** with a preview. The question titles are the fields:

- Header questions (timestamp, email, score, date, time, week, day, responsible) only label the submission.
- Questions named `Group - Field` with the same group form one card (e.g. `Opening - Number` and `Opening - Title`); every other question is its own card, in form order.
- An unanswered question gives an empty card, so positions stay stable.

## Lookup table

Optional, in *Settings › Import*: a Markdown table that maps numbers to titles. If an imported entry has a number but no title, the title is filled in.

```markdown
| No | Title |
|----|-------|
| 123 | Opening |
```
