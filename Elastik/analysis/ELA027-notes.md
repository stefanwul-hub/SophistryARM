# ELA027 — rééchantillonneur interne du processeur élastique

28 novembre 2026. Référence Elastik 1.5.2.3 i386, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

Le port reprend le rééchantillonneur flottant construit par `0x2a7444`. Il sert aux processeurs élastiques par la fabrique `0x28c090`. La classe native construit les tables de coefficients, calcule la quantité d’entrée requise, produit des trames PCM et conserve l’historique entre les appels. Son interface accepte des échantillons entrelacés et des changements de rapport pendant une séquence. [API C++](../src/OriginalElasticResampler.h) · [Implémentation](../src/OriginalElasticResampler.cpp)

## Calculs conservés

Les coefficients suivent le sinc et la fenêtre de Kaiser de l’i386. Le port conserve les arrondis float32 des tables et la division en double après l’appel système à `sin`. Chaque table est accompagnée des différences de coefficients utilisées par l’interpolation.

Le noyau `0x2a669e` avance une phase en double et utilise sa conversion fixe pour sélectionner les coefficients. Les contributions de part et d’autre de la phase sont accumulées séparément en float32, puis réunies avec le gain d’origine. La réduction de fréquence adapte le pas dans la table et le gain.

La routine `0x2a6b28` conserve les échantillons nécessaires entre les blocs et augmente la marge lorsque le rapport le demande. La réinitialisation remet les compteurs, la phase et le stockage à leur état initial. Le port valide les tailles et les rapports avant de modifier l’historique. Une entrée rejetée conserve l’état précédent.

## Vérification

Le banc exécute les vraies instructions i386 de construction des tables, de calcul des besoins, de réinitialisation et de production PCM. Les liaisons fournissent les allocations et les fonctions mathématiques système `sin`, `ceil` et `floor`. Les impulsions, signaux constants et données PCM déterministes servent d’entrées communes aux deux versions.

Les **74 séquences**, **888 appels** et **124 941 trames de sortie** concordent bit à bit sur Linux x86‑64, ARM64 sous QEMU et x86‑64 avec ASan+UBSan. Les comparaisons incluent les tables, les compteurs, la phase et les échantillons. Le corpus couvre les qualités 1, 3, 6 et 16, la qualité maximale 120, les nombres de canaux 1, 2 et 4 et un cas à 48 canaux. Les rapports fixes et variables, les blocs vides ou courts et les réinitialisations sont exercés dans les séquences. Huit validations natives vérifient les rejets et la préservation de l’état.

Le rapport ELA026 repasse à l’identique sur x86‑64. L’objet Mach‑O ARM64 du rééchantillonneur a été compilé et son en-tête vérifié. L’analyse sélectionne 19 fonctions, dont 17 nouvelles, pour un total de 643. [Rapports ELA027](../evidence/ELA027) · [Analyse Ghidra](ELA027-original-elastic-resampler-decompiled.zip)

Les autres calculs du processeur élastique et leur raccordement à la boucle ELA026 restent à porter. Le composant Audio Unit installable et le rappel de projets Logic ou Live restent à réaliser et à vérifier sur macOS.

```sh
python3 scripts/build_planar_sum_probe.py --kind elastic-resampler --output work/ElasticResamplerProbe
python3 scripts/compare_original_elastic_resampler.py reference/Elastik.i386 work/ElasticResamplerProbe \
  --platform local --output work/elastic-resampler.json
```
