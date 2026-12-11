/**
 * Textbox Studio: Antworten eines Google-Formulars ohne Freigabe der Tabelle abrufen.
 *
 * Wofür: Die Antworten-Tabelle bleibt privat. Dieses Skript läuft in deinem Google-Konto
 * und gibt die Antworten als CSV nur an Aufrufe mit dem richtigen Geheimwort heraus.
 * Kein Google-Cloud-Projekt, kein OAuth-Token im Plugin nötig.
 *
 * Einrichtung (einmalig, etwa 3 Minuten):
 *   1. In Google Forms unter „Antworten“ → „In Tabellen verknüpfen“ die Antworten-Tabelle anlegen.
 *   2. Die Tabelle öffnen → „Erweiterungen“ → „Apps Script“.
 *   3. Den Inhalt dieser Datei dort einfügen und unten bei GEHEIMWORT ein langes, zufälliges
 *      Wort eintragen (z. B. 30 Buchstaben und Ziffern).
 *   4. „Bereitstellen“ → „Neue Bereitstellung“ → Typ „Web-App“:
 *        Ausführen als: Ich
 *        Zugriff: Jeder
 *      → „Bereitstellen“, Zugriff einmal erlauben, die Web-App-URL kopieren.
 *   5. In OBS: Textbox Studio → Datenarchiv → „Daten von URL“ → Quelle „Link“ und als URL
 *        <Web-App-URL>?key=<GEHEIMWORT>
 *      eintragen. Die Antworten erscheinen unter „Einreichung auswählen“.
 *
 * Wer die URL mit dem Geheimwort kennt, kann die Antworten lesen. Das Geheimwort daher nicht
 * weitergeben; zum Sperren ein neues Geheimwort eintragen und neu bereitstellen.
 */

const GEHEIMWORT = 'hier-ein-langes-zufaelliges-wort-eintragen';

// Blatt mit den Antworten: leer = erstes Blatt der Tabelle.
const BLATT_NAME = '';

function doGet(e) {
  const key = e && e.parameter ? e.parameter.key : '';
  if (!GEHEIMWORT || GEHEIMWORT.indexOf('hier-ein-') === 0 || key !== GEHEIMWORT) {
    // Leere Antwort: das Plugin meldet „Keine Einträge gefunden“.
    return ContentService.createTextOutput('');
  }
  const book = SpreadsheetApp.getActiveSpreadsheet();
  const sheet = BLATT_NAME ? book.getSheetByName(BLATT_NAME) : book.getSheets()[0];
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
