# MD Lectern Showcase – Schaufenster

Dieses Dokument enthält jeden Blocktyp, den MD Lectern zeichnet. This document contains every
block type MD Lectern renders, so a single look at it shows whether anything is broken.

## Inline-Formatierung / Inline formatting

Ein Absatz mit **fettem Text**, *kursivem Text*, ***beidem zugleich***, `inline code`,
~~durchgestrichenem Text~~ und einem [Link zur Qt-Doku](https://doc.qt.io). Eine Autolink-Adresse:
https://example.org/markdown. A [relative link](other.md) and a jump to
[the table section](#tabelle--table).

Sonderzeichen müssen sicher bleiben: <b>kein fett</b>, 3 < 5 & 7 > 2, "Anführungszeichen" und
'apostrophes'. Umlaute: Ärger, Öl, Übermut, Straße.

### Überschrift Ebene 3

#### Überschrift Ebene 4

##### Überschrift Ebene 5

###### Überschrift Ebene 6

## Listen / Lists

- Äpfel
- Birnen
  - Williams Christ
  - Abate Fetel
    - sehr reif
- Kirschen

1. Wasser kochen
2. Tee hineingeben
   1. drei Minuten für schwarzen Tee
   2. zwei Minuten für grünen Tee
3. Genießen

Eine eigene Liste, die bei sieben beginnt / A separate list that starts at seven:

7. A list that starts at seven
8. and keeps counting

### Aufgabenliste / Task list

- [x] Gerüst bauen
- [x] Blockmodell festlegen
- [ ] Parser schreiben
  - [ ] Tabellen
  - [x] Durchstreichen

## Zitat / Quote

> Ein Zitat mit einem Absatz und *Betonung*.
>
> - ein Listenpunkt im Zitat
> - noch einer, mit `code`
>
> > Ein verschachteltes Zitat. A nested quote.

## Code

```cpp
#include <iostream>

int main() {
    // Greet the reader.
    std::cout << "Hallo, Welt!" << std::endl;
    return 0;
}
```

```python
def fibonacci(limit: int) -> list[int]:
    """Return the Fibonacci numbers below limit."""
    numbers = [0, 1]
    while numbers[-1] + numbers[-2] < limit:
        numbers.append(numbers[-1] + numbers[-2])
    return numbers
```

```bash
#!/usr/bin/env bash
for file in *.md; do
    echo "Found: $file"
done
```

```
Ein Code-Block ohne Sprache. A fence without a language.
```

## Mermaid

```mermaid
flowchart LR
    Datei[Markdown-Datei] --> Parser
    Parser --> Blöcke
    Blöcke --> Ansicht{Sichtbar?}
    Ansicht -- ja --> Zeichnen
    Ansicht -- nein --> Warten
```

```mermaid
sequenceDiagram
    participant Leser as Reader
    participant App as MD Lectern
    Leser->>App: Datei öffnen
    App->>App: Parsen im Hintergrund
    App-->>Leser: Blöcke anzeigen
```

## Tabelle / Table

| Frucht   | Farbe  | Preis (€) |
|:---------|:------:|----------:|
| Apfel    | grün   |      0,40 |
| Banane   | gelb   |      0,25 |
| Kirsche  | **rot**|     12,90 |
| `Kiwi`   | braun  |      0,60 |

## Bilder / Images

Ein lokales PNG:

![Ein Farbverlauf](img/gradient.png "Farbverlauf als PNG")

Ein lokales SVG:

![A small diagram](img/diagram.svg)

Ein Bild aus dem Internet, das erst nach einem Klick geladen wird:

![Qt logo](https://upload.wikimedia.org/wikipedia/commons/0/0b/Qt_logo_2016.svg "Remote image")

---

## Roh-HTML / Raw HTML

<div class="warning">
  <script>alert("Dieses Skript darf nie laufen.");</script>
  <p>HTML wird nur als Text gezeigt.</p>
</div>

## Ein sehr langer Absatz / A very long paragraph

Es war einmal ein kleiner Leser, der Markdown-Dateien liebte und jeden Abend eine neue öffnete,
um zu sehen, wie schön die Überschriften, Listen und Tabellen darin gezeichnet wurden, und weil
er das Fenster gern größer und kleiner zog, um zu prüfen, ob der Text sauber neu umbricht, ohne
dass der Speicher dabei immer weiter wächst, schrieb er diesen Absatz absichtlich sehr lang. The
paragraph goes on in English to make sure that mixed languages wrap just as well: a reader should
be able to resize the window hundreds of times, scroll from the top to the bottom and back again,
search for a word that appears only here, such as Zitronenfalter, and still find the reading
column calm, centered and comfortable, with lines that never grow wider than the eye can follow
and never shrink so narrow that every second word starts a new line. Danach kehrt der Absatz
zurück ins Deutsche, erzählt noch ein wenig von Teetassen, Regentagen und geduldigen Compilern,
und endet schließlich mit einem Punkt, damit auch der letzte Satz zeigt, dass Umbrüche am Ende
eines langen Blocks genauso ordentlich aussehen wie am Anfang.
