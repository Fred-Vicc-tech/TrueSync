# Ändringar

## v1.5 (2026-12-23)
- Småslagen: klick på en triangel ger en kort linje som kan dras dit slaget ska. Dubbelklick tar bort den. Slag utan triangel läggs till med dubbelklick. RESET HITS tar bort alla rättningar.
- 1/4, 1/8 eller 1/16 på varje slave: hur små slag spåret följer när de rättas. Äldre projekt med rättade slag öppnas med 1/16, som förut.
- REDO, Ctrl+Z och Ctrl+Y. Förra versionen av varje spår sparas, så att UNDO och REDO byter ljud direkt. UNDO av x2, /2 och FIND BEATS tar också tillbaka BPM.
- Beginning och Last start spelar direkt. LOAD MASTER och LOAD SLAVE läser alltid in filen på nytt.

## v1.4.1 (2026-12-23)
- BPM-rutan: det gamla talet är alltid markerat och ersätts när man skriver, även efter dubbelklick. Skrivandet avbryts inte när musen flyttas. Orimliga tal ger ett meddelande.
- Dubbelklick i BPM-rutorna på tempolinjen: skriv in låtens BPM, eller den valda punktens, med två decimaler.
- Kurvan snäpper till rak linje inom 6 pixlar, och linjen blir orange när den är rak.

## v1.4 (2026-12-23)
- Tempolinjen syns alltid. Dubbelklick på den lägger till en punkt på närmaste 1/8, dubbelklick på en punkt tar bort den. Drar man i linjen mellan två punkter med olika BPM blir den en kurva.
- Beginning, Last start, PLAY och STOP. Loopraden under taktnumren (hela takter, bara för PLAY).
- Mushjulet zoomar alltid runt markören. Vyn följer PLAY-strecket bara när det syns i den vy man valt.
- ADD, DELETE och TEMPO är borttagna. AUTO under GRID heter FIND BEATS. Spårens knapp visar metoden, till exempel AUTO: SMOOTH.
- Förslagen i översikten visar trummisens BPM. Projekt och mallar från tidigare versioner öppnas som förut.

## v1.3 (2026-12-23)
- LOAD MASTER (trumspåret) och LOAD SLAVE: alla spår följer mastern och räknas om av sig själva i bakgrunden.
- PLAY spelar alla spår tillsammans, med S och M på varje rad.
- EXPORT sparar alla spår på en gång på skrivbordet: BPM i filnamnen, lika långa, samma nivåändring för alla.
- BPM kan skrivas in. TEMPO-punkterna följer låtens BPM i steg om 0,20.

## v1.2 (2026-12-23)
- TEMPO har fria punkter: dubbelklick lägger till eller tar bort, varje punkt har eget BPM som visas när man pekar på den.
- PLAY flyttas i raden med taktnumren (klicka, dra eller dubbelklicka för att spela därifrån). Klick i vågformen fungerar även när hela låten syns.
- Låten kan sluta i ett annat tempo. Rutorna under rattarna är borttagna. Projekt och mallar från v1.1 öppnas som förut.

## v1.1 (2026-12-23)
- TEMPO: egna tempoändringar med en linje i vågformen (steg om 0,2 BPM och 1/8), punkterna visas som takt.slag.16-del för tempoautomationen.
- Svaga förslag i översikten där trummisen tydligt bytt tempo i minst fyra takter.

## v1.0.1 (2026-12-23)
- Griden följer kicken: egen kickigenkänning som mäter anslaget mot kickens egen vågform. Hi-hat och virvel som börjar
  10-30 ms före kicken drar inte längre taktslaget fel (v1.0 gjorde ett riktigt trumspår ojämnare).
- Ettan: virveln läggs på 2 och 4 även när kicken spelar på alla fyra slagen.
- Föreslaget BPM har två decimaler (som i Live) i stället för närmaste heltal.
- Inga skarvar läggs på flams. Mallar och projekt från v1.0 går att öppna; tryck på AUTO för en ny grid.

## v1.0 (2026-12-22)
- Första versionen: grid från trumspåret, redigering, BPM, TIGHTEN, HUMANIZE (samma drift som i TrueStep), SPLICE/SMOOTH/AUTO,
  PLAY med CLICK, mallar (`.grid`) och export av alla spår i 44,1 kHz 24 bitar.
