# ELA026 — boucle de rendu hors ligne et fondu du résultat

28 novembre 2026. Référence Elastik 1.5.2.3 i386, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

Le port exécute la boucle qui alimente un processeur hors ligne à partir du plan ELA025. Il récupère les blocs de sortie, applique le fondu final et construit un échantillon PCM en mémoire. Cet échantillon possède un lecteur de fichier compatible avec la voix native. La durée de vie du PCM suit celle du handle partagé. Un échec laisse le handle de résultat vide. [API C++](../src/OriginalProgramSampleRender.h)

Le processeur est fourni par l’appelant au moyen des opérations de configuration, de demande de trames, de traitement et de vidage. Le port des calculs élastiques internes reste à effectuer. La validation de ce jalon porte sur la boucle et le PCM échangé avec ce processeur.

## Comportements repris

La routine `0x1c4930` récupère les demandes d’entrée du processeur et récupère ses sorties par blocs de 512 trames. Le dernier bloc d’entrée reçoit du silence sur sa partie manquante. L’appel au processeur conserve le nombre de trames demandé, y compris ce complément. Une demande d’entrée nulle peut produire plusieurs blocs de sortie avant une nouvelle lecture. Après la fin de la source, la boucle utilise les appels de vidage et la dernière portion disponible.

La longueur attendue suit le calcul en float32 d’ELA025. La fin du résultat applique le fondu de `0x1c47a8`, dont chaque pas soustrait 0,01 en double avant retour en float32. Un processeur qui se termine plus tôt peut produire un échantillon plus court, selon les données qu’il restitue au dernier appel.

Pour un résultat inférieur à 99 trames, le calcul d’origine peut commencer le fondu avant le début du tampon. Le port avance la rampe sur ce préfixe sans accès mémoire négatif et conserve les mêmes échantillons dans la plage valide. La sonde réserve ce préfixe dans la mémoire i386 pour comparer les sorties. Les demandes de trames hors capacité et les échecs de lecture ou de traitement retournent un statut avec un résultat vide.

## Vérification

La sonde exécute les corps i386 du traitement hors ligne et du fondu final. Elle fournit un processeur déterministe qui demande différentes tailles d’entrée et produit des blocs connus. Elle compare les appels, le PCM final, le gain de fin et la relecture du résultat par le moteur de voix i386. La source PCM, le processeur, l’écriture du fichier et les notifications de fin sont des liaisons du banc. Le côté natif conserve le résultat dans un échantillon en mémoire.

Les **130 séquences**, **1 374 écritures de blocs** et **86 223 trames PCM** concordent bit à bit sur Linux x86‑64, ARM64 sous QEMU et x86‑64 avec ASan+UBSan. Les essais couvrent les sources mono et stéréo, les entrées vides ou très courtes, les blocs complétés par du silence et les différentes fins de vidage. **116 séquences** relisent ensuite le résultat dans une voix native et comparent ses trois blocs avec l’i386. Neuf cas natifs vérifient les échecs, dont des interruptions après un début de rendu.

Les 790 blocs d’ELA024 repassent à l’identique. L’objet Mach‑O ARM64 a été compilé et son en-tête vérifié. L’analyse sélectionne 28 fonctions, dont 5 nouvelles, pour un total de 626. [Rapports ELA026](../evidence/ELA026) · [Analyse Ghidra](ELA026-original-offline-render-decompiled.zip)

Le prochain raccordement concerne le processeur élastique interne, puis le cache des échantillons transformés et leurs changements dans une instance active. L’intégration Audio Unit et le rappel de projets Logic ou Live restent à valider sur macOS.

```sh
python3 scripts/build_planar_sum_probe.py --kind sample-render --output work/ProgramSampleRenderProbe
python3 scripts/compare_original_program_sample_render.py reference/Elastik.i386 work/ProgramSampleRenderProbe \
  --platform local --output work/program-sample-render.json
```
