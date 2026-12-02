# ELA028 — FFT et reconstruction des blocs du moteur élastique classique

2 décembre 2026. Référence Elastik 1.5.2.3 i386, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

ELA028 porte la paire de FFT réelles du chemin CPU portable du moteur classique, puis le fenêtrage et la reconstruction des blocs qui l’entourent. L’étage natif calcule un spectre à partir de l’historique PCM. Il reçoit ensuite un spectre de synthèse, calcule la FFT inverse, additionne les contributions dans l’historique de recouvrement et fournit le prochain bloc PCM normalisé. [FFT](../src/OriginalElasticFft.h) · [Blocs d’analyse et de synthèse](../src/OriginalElasticFrames.h)

## Calculs conservés

Les noyaux `0x2b9f1e` et `0x2ba80c` utilisent une FFT réelle en place avec permutation des indices et papillons successifs. Le spectre conserve la disposition d’origine : parties réelles de 0 à N/2, puis parties imaginaires de N/2−1 à 1. Le gain aller est 2/N ; la paire aller-retour retourne deux fois l’entrée. Le facteur 0,5 de l’étage de synthèse est donc conservé séparément.

Les tables sin/cos sont celles construites par `0x2ac034`. Le pas angulaire est arrondi en float32 avant son élargissement en double ; son troisième harmonique est calculé en double. Les produits et sommes des noyaux gardent leur ordre en float32. Les instructions de l’inverse calculent notamment `différence + (valeur + valeur)` ; une lecture littérale de la décompilation C aurait changé cet arrondi.

Les étapes 0 et 4 de `0x2ad7ea` fournissent les calculs de fenêtrage et de recouvrement. Le port conserve la fenêtre sinus, le déplacement circulaire des deux demi-fenêtres dans un FFT deux fois plus grand, les zéros centraux et la normalisation du recouvrement d’après le pas de sortie. L’historique d’entrée avance comme dans l’étape 1. L’API traite un canal par instance ; le banc vérifie aussi deux instances dans le même contexte original stéréo.

Les plans FFT acceptent les puissances de deux de 2 à 65 536. L’API de blocs couvre les fenêtres de 16 à 32 768, avec un pas d’entrée de 1 à la taille de fenêtre et un pas de sortie de 1 à sa moitié. Ces bornes décrivent cette interface partielle. Les réglages de rapport à chaud du processeur complet ne sont pas encore raccordés. Une configuration ou une entrée rejetée conserve l’état précédent.

## Vérification

| Corpus | Séquences par configuration | Éléments comparés |
| --- | ---: | --- |
| FFT réelles | 384, sur 16 tailles | 512 appels de noyau ; 4 194 240 valeurs transformées ; 12 585 792 octets de résultats et sentinelles |
| Tables FFT | 13 constructions, de 16 à 65 536 | 261 904 octets de coefficients sin/cos |
| Fenêtrage et reconstruction | 27, soit 270 blocs et 450 blocs par canal | 918 480 valeurs PCM ; 69 548 640 octets incluant spectres, fenêtres et historiques |

Les deux corpus concordent bit à bit sur Linux x86‑64, ARM64 Linux sous QEMU et x86‑64 avec ASan+UBSan. Les noms et empreintes des cas concordent entre ces trois configurations. Les contrôles natifs couvrent douze rejets FFT et treize rejets de l’API de blocs, avec préservation des données et de l’état. Le corpus comprend des impulsions, des signaux constants, une alternance de signe, une sinusoïde, des valeurs PCM déterministes, des pas d’entrée/sortie distincts et deux remises à zéro par séquence de blocs.

Le banc exécute les vraies instructions i386 du constructeur et des noyaux. Les tables et fenêtres ne sont pas injectées. Les allocations, opérations mémoire et fonctions mathématiques système sont des liaisons explicites. Le corpus de blocs exécute aussi l’étape 1 de l’original, dont il consomme le déplacement de l’historique. Ses calculs de phase s’exécutent, mais leurs résultats ne sont pas comparés ni utilisés pour modifier le spectre de synthèse.

Le spectre de synthèse est soit le spectre d’analyse inchangé, soit un spectre déterministe fourni séparément. **Les étapes 2 et 3 de modification spectrale sont exclues de ce corpus. Celui-ci ne démontre pas un étirement temporel ou un changement de hauteur complet.** Les calculs de phase, les décisions spectrales et l’ordonnancement du processeur restent à porter et à relier au rééchantillonneur ELA027 et à la boucle hors ligne ELA026.

Le corpus du rééchantillonneur ELA027 repasse à l’identique sur x86‑64. Les deux nouveaux fichiers de calcul sont compilés avec les avertissements stricts et produisent des objets Mach‑O ARM64 dont les en-têtes sont vérifiés. Aucun code n’a été exécuté sur macOS dans ce jalon. L’AU installable, les validations Logic/Live et le rappel d’un projet d’époque restent à réaliser.

## Analyse et sauvegarde

L’analyse sélectionne 17 fonctions, dont 16 nouvelles, pour un total de 659 fonctions distinctes sélectionnées depuis ELA001. Les bornes de quatre corps sans métadonnées de déroulement sont vérifiées par parcours des instructions et des sauts directs ; le relevé inclut leurs empreintes. L’outil Ghidra accepte désormais les tailles explicites jusqu’à 65 536 octets pour couvrir le constructeur de 5 270 octets. [Bornes vérifiées](../evidence/ELA028/original-function-bounds.json) · [Archive C/ASM](ELA028-original-elastic-frames-decompiled.zip) · [Preuves](../evidence/ELA028)

Les étapes intermédiaires sont publiées dans les commits `b703941dce7c519132ca49fbffa59d3d7adda1ab` et `e239fe0f4a48ac438cafe828dd735e1fda5dea32`. Le checkpoint complet contient les sources, sondes, preuves, notes et analyses. L’installateur original reste dans la référence privée ; seules des publications sous `Elastik/` sont réalisées.

```sh
python3 scripts/build_planar_sum_probe.py --kind elastic-fft --output work/ElasticFftProbe
python3 scripts/compare_original_elastic_fft.py reference/Elastik.i386 work/ElasticFftProbe \
  --platform local --output work/elastic-fft.json
python3 scripts/build_planar_sum_probe.py --kind elastic-frames --output work/ElasticFramesProbe
python3 scripts/compare_original_elastic_frames.py reference/Elastik.i386 work/ElasticFramesProbe \
  --platform local --output work/elastic-frames.json
python3 scripts/verify_elastic_function_bounds.py reference/Elastik.i386 \
  --output work/elastic-function-bounds.json
```

Les commandes nécessitent les dépendances de `requirements-probe.txt` et `requirements-analysis.txt`. Sur Mac, le script de compilation choisit le compilateur Xcode. Les options de compilation et les limites d’exécution sont consignées dans [verification.json](../evidence/ELA028/verification.json).
