# META.CORE1 — zentraler Metadata Resolver (Public API v1)

Status: Quellcode-Slice auf `main`; produktive Abnahme erst nach lokalem
inkrementellem Daemon-Build, Tests und yaVDR-Prüfung.

## Einziger automatischer Matching-Vertrag

`POST /api/v1/backends/{backendId}/metadata/resolve`

Ein authentifizierter Client mit der bereits vorhandenen
`recordings.view`-Berechtigung für den ausgewählten Backendkontext
verwendet `Content-Type: application/json`.

Serienepisode:

```json
{"title":"Star Wars-Andor","kind":"series","seasonNumber":2,"episodeNumber":4}
```

Optionale Episodentitel-Evidenz zur Unterscheidung gleichnamiger Serien:

```json
{"title":"Harbor Watch","kind":"series","seasonNumber":1,"episodeNumber":8,"episodeTitle":"Das geheimnisvolle Signal"}
```

`episodeTitle` ist **optional** und stammt aus der vorhandenen
Quellidentität (z. B. Dateiname hinter `S01E08`). Sowohl die einzelne
Serienvorschau als auch der Stapelimport übergeben es bei vorhandener
Folgenbezeichnung; der Public-v1-Referenzclient unterstützt das Feld
ohne inkompatible Änderung älterer Aufrufe.

Film:

```json
{"title":"Forrest Gump","kind":"movie","year":1994}
```

Die Jahresangabe ist für Filme und Serien optional. Bei gleichnamigen
Serien wird das Jahr des **Serienstarts** aus TMDb `first_air_date`
verglichen (nicht das Ausstrahlungsjahr einer einzelnen Folge).
Bei `Foundation (2021)` ist `year: 2021` daher entscheidend.
Bei mehreren gleich guten Serien-Titeltreffern berücksichtigt der Resolver
jetzt die **konkrete Folge**: Er liest für jeden solchen Kandidaten die
vorhandene TMDb-Staffelliste, prüft die exakten Staffel-/Folgenkoordinaten
und vergleicht den optionalen Quell-`episodeTitle` mit dem lokalisierten
Folgentitel sowie gegebenenfalls dem Originaltitel. Nur ein einzelner
bestbewerteter Episodentreffer führt zu `matched` und liefert genau
diese bestätigte Serien-/Episoden-ID. Mehrere identische, fehlende oder
nicht passende Titelbelege ergeben weiterhin `ambiguous`. Ohne
`episodeTitle` bleibt das bisherige Titel-/Jahrverhalten unverändert.
Ein Providerfehler bleibt HTTP 503. Ein bloß vorhandener `S01E08`-Eintrag
allein wählt **keine** Serie aus; es gibt keine film- oder serientitelspezifische
Ausnahme.

Ohne hinreichende Identität bleibt das Ergebnis `ambiguous`.

Der Resolver verwendet den **vorhandenen** `TmdbRecordingMetadataCandidateProvider`
mit dessen konfiguriertem Credential-/Sprachmodell. Seit MT.META7.2
(Quellcode-Slice 14.11.2026) gelten generische, sprachneutrale
Titelhinweise: Satzzeichen, gebräuchliche Artikel, Teil-/Kapitelbezeichnungen
(`Deel`, `Teil`, `Part`, `Chapter` usw.), numerische und ausgeschriebene
Folgenummern sowie sinnvoll abgetrennte Serientitel können die
*Kandidatensuche* erweitern. TMDb-`title` **und** `originalTitle` werden
anschließend aber erneut gegen den vollständigen Ursprungstitel bewertet.
Eine Verkürzung allein ist niemals ein Trefferbeleg. Mit dem optionalen
Jahr wird weiterhin das Film-Release bzw. der Serienstart abgeglichen;
bei Serien folgt die genaue Staffel-/Episodenprüfung. Nur ein eindeutiger
Kandidat darf `matched` ergeben; gleich starke Kandidaten bleiben
`ambiguous`. Providerprobleme liefern weiterhin HTTP 503.

Eindeutige Episode:

```json
{
  "status":"matched",
  "mediaType":"episode",
  "series":{"kind":"series","providerId":"tmdb","externalNamespace":"tv","externalId":"1399","title":"Star Wars: Andor"},
  "episode":{"kind":"episode","providerId":"tmdb","externalNamespace":"tv-episode","externalId":"123","parentExternalId":"1399","title":"Waren Sie schon einmal in Ghorman","seasonNumber":2,"episodeNumber":4}
}
```

Die vollständigen Serien-/Episodenobjekte besitzen die bereits etablierten
`RecordingMetadataCandidate`-Eigenschaften (`overview`,
`posterReference`, `originalTitle`, `releaseDate` etc.).

Andere Ergebnisse (HTTP 200): `{"status":"not_found"}` oder
`{"status":"ambiguous"}`. Invalides Format: HTTP 400; nicht
verfügbarer Provider: HTTP 503; unzulässige Berechtigung nach bestehendem
HTTP-Gate.

## Regeln

- **Read-only.** Keine DB- oder `info`-Mutation, kein Import und keine
  Auftragsreservierung durch `resolve`.
- Metadaten nur durch den bestehenden expliziten
  `/api/backends/{backendId}/recordings/metadata/assign`-Weg speichern.
  Das zugehörige Revisions-/Konfliktverhalten bleibt erhalten.
- Home und Media Tools nutzen den zentralen Resolver bei der
  automatischen Episodenerkennung. Die vorhandenen manuellen
  `search`/`seasons`/`episodes`-Routen bleiben für bewusst gewählte
  Treffer verfügbar.
- Der Referenzclient exportiert `resolveMetadata(options)`, damit
  Samsung/VIDAA und neue Clients keine eigenen TMDb-Titelmatcher schreiben.
- Kein Frontend-Polling: Der Resolver ist eine synchrone, durch eine
  Nutzeraktion/Quellenauswahl angestoßene Lookup-Operation. Dauerhafte
  Import-Operationen bleiben im bestehenden SSE-/Core-Vertrag.
- Kein neuer TMDb-Provider, keine zweite Datenbank oder separate Berechtigungsrolle.

## Grenzen und nächste Slices

MT.META7.2 vereinheitlicht den automatischen Film- und Serien-Resolver:
Media Import verwendet `POST /metadata/resolve` auch für Filme,
statt im Browser einen separaten TMDb-Exakttitelvergleich auszuführen.
Die manuelle Such-/Auswahloberfläche bleibt für mehrdeutige oder nicht
aufgelöste Titel vorhanden. Der Resolver ist **keine unscharfe KI-Suche**:
Eine vollständig anders übersetzte Filmbezeichnung ohne passenden
lokalisierten Titel oder `originalTitle` lässt sich daraus nicht
zuverlässig ableiten. Zusätzliche Kandidaten sind kein Grund, willkürlich
eine falsche TMDb-ID zu übernehmen. Serien-ID-Wiederverwendung für ganze
Staffeln (META7.3), vollständiges Artwork (META7.4) und persistente
Import-/Bestands-Übernahme (META7.5) sind separate Slices.
Quellcode ist noch nicht als reales yaVDR-Deployment von META7.2 abgenommen.

Die Samsung- und VIDAA-Repositorys müssen den neuen API-v1-Aufruf selbst
integrieren und auf echten TVs abnehmen; die Server-Schnittstelle ist dafür
nun zentral definiert.


## Public-v1-Kandidaten-Artwork

`GET /api/v1/backends/{backendId}/metadata/artwork`

Der authentifizierte Client verwendet seine vorhandene
`recordings.view`-Berechtigung für den angeforderten Backendkontext.

Query-Parameter:

- `externalNamespace` (optional, Standard: tv)
- `externalId`
- `posterReference`

Die Werte stammen aus dem vorhandenen Metadata-Kandidaten.

Beispiel:

    GET /api/v1/backends/default/metadata/artwork?externalNamespace=movie&externalId=13&posterReference=%2Fexample.jpg

Der Endpunkt liefert bei Erfolg die Bilddaten mit dem vom
vorhandenen Artwork-Service ermittelten Content-Type. Erfolgreiche JPEG-, PNG- und WebP-Antworten erhalten wie die Aufnahme-Artwork-API `Cache-Control: private, max-age=300`. Clients dürfen nur nach aktueller autorisierter Kandidatenauflösung exakt referenzierte Bilder im selben Credential-/Backend-Kontext wiederverwenden. Resolver-JSON bleibt `no-store`; Fehler werden nicht als Bilder gecacht.

Browser-Sessions und gekoppelte Geräte verwenden denselben
Backend-Scope. Es werden keine neuen Grants benötigt.

Der vorhandene TMDb-Provider und Artwork-Cache bleiben
die einzigen Eigentümer der Bildmaterialisierung.
Keine Metadatenzuweisung, kein Import, keine zweite Datenbank.

Die bisherige Artwork-Settings-Route bleibt unverändert.

Status: Quellcode-Slice; produktive Laufzeitabnahme ausstehend.

## MP.9 – optionale Film-Facetten

`includeFacets: 1` fordert nach eindeutigem Film-Match die Genres und Sammlung beim vorhandenen TMDb-Provider an. Ein erfolgreicher Detailabruf liefert im Filmobjekt `genres` (Liste lokalisierter Namen), `collectionId` und `collectionName` (leer bei keiner Sammlung). Fehlende Felder bedeuten nicht verfügbar, nicht „keine Genres“. Der Match bleibt bei einem Detailfehler gültig. Ohne Parameter keine neue Provider-Abfrage; der bestätigte Film-Matching-Cache kann die bereits vorhandenen Facetten mitliefern. Keine neue Route, Rolle oder Metadatenmutation.

## MP.10b – optionale Staffelmetadaten

Bei einer bestätigten Serienepisode fordert `includeSeason: 1` zusätzlich optional `season` (bestehender Kandidatentyp `season`, Namespace `tv-season`) an. Nur dieselbe Serien-ID und exakte Staffelnummer sind zulässig; ein fehlender, mehrdeutiger oder nicht erreichbarer Staffelabruf lässt das bestätigte Episodenergebnis unberührt. Es gilt das vorhandene Providerlimit von 20 Staffeln; andernfalls Serienposter verwenden. Ohne Flag keine zusätzliche Providerabfrage. Keine Änderung an Grants, Matching, Speicherung oder bestehenden Clients. Artwork verwendet unverändert `/metadata/artwork` mit der bestätigten Kandidatenreferenz.


## IPTV.8c — Serienwurzel und VOD-Artwork

Für einen ausgewählten Film oder eine ausgewählte Serie aus dem VOD-Katalog
wird derselbe Resolver aufgerufen. Eine Serie ohne ausgewählte Folge:

```json
{"title":"Foundation","kind":"series","year":2021,"seriesOnly":1}
```

Der optionale Modus liefert bei einem eindeutigen Match
`{"status":"matched","mediaType":"series","series":{...}}` mit dem
vorhandenen Kandidatenformat und seinen Posterreferenzen. Er benötigt keine
fiktive Staffel-/Folgenidentität und ruft weder Staffeln noch Folgen ab.
`seriesOnly: 1` ist nur für `kind: series` ohne Episodenkoordinaten oder
episodenspezifische Zusatzoptionen gültig. Ohne Flag bleibt der bisherige
Episodenvertrag unverändert. Mehrdeutige Titel bleiben `ambiguous`,
Nichttreffer bleiben `not_found`, Providerprobleme bleiben HTTP 503.
Der vorhandene begrenzte Treffer-Cache wird innerhalb desselben
Backend-/Credential-/Sprachkontexts nach Film/Serie getrennt wiederverwendet.

Der gemeinsame Referenzclient (auch Browser-Client) bietet
`resolveIptvVodMetadata({backendId, item, series?, headers?, signal?})`:
Filme und Serienwurzeln verwenden den normalisierten VOD-Titel und das
bekannte Jahr, Episoden nur die exakte übergeordnete Serie und vorhandene
positive Staffel-/Folgenkoordinaten. Specials ohne positive
Staffelkoordinate können das bereits aufgelöste Serienposter verwenden.
`getMetadataArtworkImage({backendId,candidate,headers?,signal?})` liest
das Bild über die bestehende geschützte Suite-Artwork-Route; kein direkter
TMDb-Zugriff des Clients. Die bestehende `recordings.view`-Autorisierung
bleibt unverändert. IPTV-Katalogzugriff allein ist keine neue
Metadatenberechtigung.

Kein vollständiger Katalogscan, keine implizite Provideranfrage durch
IPTV-Browse, keine zweite Artwork-Persistenz, keine Aufnahmezuweisung.
Die spätere VOD-Oberfläche entscheidet anhand sichtbarer/fokussierter
Auswahl und bestehender Lade-/Abbruch-Lifecycle-Regeln, welche Metadaten
angefordert werden; bei fehlender Berechtigung, nicht eindeutigem Treffer
oder Providerfehler bleibt der originale VOD-Katalog verwendbar.
