# ELA029 — phase, pics spectraux et rendu du cœur classique

2 décembre 2026. Référence Elastik 1.5.2.3 i386, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

ELA029 relie les cinq étapes du cœur spectral classique dans son mode de phase par défaut, avec des pas d’entrée et de sortie fixes. L’entrée est constituée de blocs PCM par canal. Le port calcule les FFT, les phases, les pics et leurs affectations, les coefficients de traitement des transitoires, les rotations du spectre et le PCM de sortie par recouvrement. Le spectre de synthèse est calculé dans le port. [API](../src/OriginalElasticSpectral.h) · [Implémentation](../src/OriginalElasticSpectral.cpp)

## Enchaînement conservé

Le noyau `0x2ad7ea` s’exécute dans l’ordre des cinq étapes d’un canal, puis du canal suivant. L’analyse conserve les phases précédentes et l’avance attendue de chaque bande. Le premier canal fournit les magnitudes utilisées pour la sélection des pics et les décisions sur les transitoires. Les canaux suivants utilisent son repère de phase pour conserver leur relation avec ce canal.

La routine `0x2a352c` calcule les affectations de fréquence, recherche les passages qui délimitent les pics, filtre les candidats, puis les rapproche des bandes concernées. Les emplacements non réécrits des tableaux et leurs sentinelles sont conservés entre les appels. La routine `0x2a4934` compare les énergies et leurs variations dans les régions de pics ; ses décisions choisissent le rapport temporel ou un coefficient unitaire. Le calcul du premier canal et la propagation de `0x2a519a` fournissent les rotations de phase appliquées au spectre.

L’ordre des arrondis est conservé. Pour l’avance de phase, les instructions additionnent d’abord le reste et pi, puis l’avance attendue. La décompilation C présentait un regroupement différent. Les conversions float32/double autour du calcul du reste, les comparaisons strictes, les valeurs signées nulles et le cas particulier d’atan2 sont reproduits dans le domaine testé.

Les FFT et le fenêtrage/reconstruction proviennent d’ELA028. L’API accepte les fenêtres puissances de deux de 16 à 32 768, un à quatre canaux, un pas d’entrée de 1 à la fenêtre et un pas de sortie de 1 à sa moitié, avec un rapport sortie/entrée de 1/32 à 32. Le PCM fini dans l’intervalle [−32, 32] constitue le domaine accepté. Les entrées invalides sont rejetées avant toute mutation des canaux.

## Comparaison avec les instructions d’origine

Les **36 séquences**, **432 blocs**, **648 blocs par canal** et **1 750 896 valeurs PCM de sortie** concordent bit à bit sur Linux x86‑64, ARM64 Linux sous QEMU et x86‑64 avec ASan+UBSan. Les comparaisons comprennent 445 383 552 octets : PCM, spectres d’analyse, phases, historiques, pics, affectations, coefficients et énergies. Les comptes de pics et les empreintes des cas concordent entre les trois configurations.

Le corpus utilise le silence, des sinusoïdes superposées, des impulsions et du PCM déterministe. Il couvre des rapports de durée de 0,5, 1, 2 et jusqu’à 16, avec mono/stéréo et une reconstruction du contexte en cours de séquence. Quatre séquences supplémentaires comparent quatre canaux, les rapports extrêmes 1/32 et 32, puis des pas impairs distincts avec un rapport non binaire. Les treize rejets natifs préservent tout l’état spectral et les historiques. Les bornes PCM ±32 et les zéros signés sont également comparés à l’original.

Le banc appelle réellement les cinq étapes i386 et leurs calculs de pics, de transitoires et de phase. Aucun pic, coefficient de phase ou spectre de synthèse n’est fourni au moteur par le banc. Les liaisons fournissent l’allocation, les opérations mémoire et les fonctions mathématiques système `sin`, `cos`, `sinf`, `cosf`, `atan2f`, `floorf` et `div`. L’exécution de l’AU original dans son hôte n’est pas reproduite par ces liaisons.

Le corpus FFT ELA028 et le relevé de ses bornes repassent à l’identique. Le nouveau fichier de calcul est compilé avec avertissements stricts et en objet Mach‑O ARM64, dont l’en-tête est vérifié. Aucun code n’a été exécuté sur macOS dans ce jalon. [Rapports et vérification](../evidence/ELA029)

## Périmètre restant

Le mode alternatif de phase activé par le champ original `+0x88e0`, ainsi que les changements de paramètres à chaud, restent à porter. Le constructeur natif initialise le mode par défaut. Les six routines auxiliaires sont analysées, dont trois pour ce mode alternatif ; leur présence dans l’archive d’analyse ne signifie pas que ce mode est implémenté.

Le wrapper classique qui accumule les entrées, calcule les besoins, gère les rapports et la fin du flux reste à relier au rééchantillonneur ELA027 et à ce cœur spectral. La boucle hors ligne ELA026, les autres sélecteurs de processeur, le cache et la synchronisation hôte nécessitent encore ce raccordement. Le composant AU installable et le rappel d’un projet Logic/Live sur macOS restent à réaliser et à vérifier.

## Analyse et reproduction

Sept corps sélectionnés, dont six nouveaux, portent le total des fonctions distinctes sélectionnées à 665. Les bornes des six auxiliaires sont vérifiées par parcours des instructions. Pour `0x2ad7ea`, les cinq cibles de la table de dispatch sont vérifiées et parcourues : 1 578 instructions sont conservées dans le désassemblage complet. Le listing Ghidra ELA028 de cette routine ne listait que l’entrée et la sortie autour du saut calculé ; sa décompilation C couvrait déjà les cinq étapes. [Bornes et dispatch](../evidence/ELA029/original-function-bounds.json) · [Archive C/ASM](ELA029-original-elastic-spectral-decompiled.zip)

```sh
python3 scripts/build_planar_sum_probe.py --kind elastic-spectral --output work/ElasticSpectralProbe
python3 scripts/compare_original_elastic_spectral.py reference/Elastik.i386 work/ElasticSpectralProbe \
  --platform local --output work/elastic-spectral.json
python3 scripts/validate_elastic_spectral.py reference/Elastik.i386 work/ElasticSpectralProbe \
  --platform local --output work/elastic-spectral-validation.json
python3 scripts/verify_elastic_spectral_bounds.py reference/Elastik.i386 \
  --output work/elastic-spectral-bounds.json --assembly work/elastic-spectral.asm
```

Les dépendances sont dans `requirements-probe.txt` et `requirements-analysis.txt`. Sur Mac, la compilation sélectionne Xcode. Le checkpoint complet conserve les sources, sondes, preuves, notes et analyses ; les publications restent limitées à `Elastik/`.
