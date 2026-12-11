/**
 * Textbox Studio: read Google Form responses without sharing the sheet.
 *
 * The response sheet stays private. This script runs in your Google account and returns the
 * responses as CSV only to requests with the right secret. No Google Cloud project or OAuth
 * token is needed in the plugin.
 *
 * Setup (once, about 3 minutes):
 *   1. In Google Forms: Responses → Link to Sheets.
 *   2. Open the sheet → Extensions → Apps Script.
 *   3. Paste this file and set SECRET below to a long random word (e.g. 30 letters and digits).
 *   4. Deploy → New deployment → type "Web app":
 *        Execute as: Me
 *        Who has access: Anyone
 *      → Deploy, allow access once, copy the web app URL.
 *   5. In OBS: Textbox Studio → Import → From link, and enter
 *        <web app URL>?key=<SECRET>
 *      The responses appear under "Select submission".
 *
 * Anyone with the URL and secret can read the responses. Keep the secret private; to revoke
 * access, set a new secret and deploy again.
 */

const SECRET = 'put-a-long-random-word-here';

// Sheet with the responses: empty = first sheet.
const SHEET_NAME = '';

function doGet(e) {
  const key = e && e.parameter ? e.parameter.key : '';
  if (!SECRET || SECRET.indexOf('put-a-') === 0 || key !== SECRET) {
    // Empty answer: the plugin reports "No entries found".
    return ContentService.createTextOutput('');
  }
  const book = SpreadsheetApp.getActiveSpreadsheet();
  const sheet = SHEET_NAME ? book.getSheetByName(SHEET_NAME) : book.getSheets()[0];
  if (!sheet) {
    return ContentService.createTextOutput('');
  }
  const rows = sheet.getDataRange().getDisplayValues();
  const csv = rows
    .map(function (row) {
      return row
        .map(function (cell) {
          return '"' + String(cell).replace(/"/g, '""') + '"';
        })
        .join(',');
    })
    .join('\r\n');
  return ContentService.createTextOutput(csv).setMimeType(ContentService.MimeType.CSV);
}
