# ELA033 — clé du cache de rendu et chemins d’origine

30 décembre 2026. Référence i386 Elastik 1.5.2.3, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

## Comportement porté

[OriginalRenderCacheKey](../src/OriginalRenderCacheKey.h) reproduit la construction de `0x14b680` et la conservation d’une clé non nulle jusqu’à son invalidation. Une absence de clé est recalculée lors de l’appel suivant. La clé encode le chemin de banque, le chemin parent du son, le nom sans extension, l’algorithme du programme, le mode archivé, le tempo cible à deux décimales, les deux réglages de hauteur et l’extension d’origine. La lecture directe n’a pas de clé.

La variante du GNNumberFormatter employée ici borne le tempo entre 0 et 1000, puis formate le float32 avec deux décimales. Le port conserve les arrondis aux demi-unités et le zéro signé. Le séparateur décimal est une entrée du service hôte, avec `.` par défaut. Deux tempos voisins peuvent donc partager une clé ; le port conserve cette règle d’origine.

Les helpers de chemin conservent leurs particularités : un chemin relatif sans slash sert aussi de parent, les doubles séparateurs ne sont pas normalisés et les extensions des noms commençant par un point suivent les opérations originales. Ces helpers comparent seulement l’octet bas des unités UTF-16. Ainsi, certaines lettres dont cet octet vaut `/` ou `.` sont traitées comme séparateurs. [OriginalLegacyPath](../src/OriginalLegacyPath.h) reprend ce comportement ; le calcul du tempo dans le nom utilise aussi le basename corrigé.

`ProgramSamplePreparation` contient maintenant `render_cache_key`. Le résolveur la calcule avec le plan et les champs décodés du mapping. Ce checkpoint prépare le nom et son cache local ; il ne porte pas encore l’ordonnanceur des travaux ni le stockage des fichiers de rendu.

## Vérification

Le banc exécute le getter original, le GNNumberFormatter et les helpers de chemin. Les frontières GN restent liées : allocation et références, stockage des chaînes UTF-16, ajout/remplacement/interpolation, stockage des modèles, tempo source et préférence de séparateur. La conversion originale vers l’encodage 0 s’exécute pour les comparaisons Unicode. `sprintf` est lié à `snprintf` de la libc hôte, avec locale numérique C et une précision littérale fixe. Chaque séquence utilise une VM de référence neuve ; les requêtes successives d’une même séquence conservent leur état.

Les **122 séquences / 130 requêtes / 11 122 octets comparés** concordent sur x86‑64, ARM64/QEMU et ASan+UBSan. Elles couvrent noms absolus/relatifs, racine et chemins vides, doubles slashs, extensions inhabituelles, Unicode, bornes du tempo, arrondis, plusieurs séparateurs décimaux, entiers signés extrêmes, absence de programme, lecture directe et invalidation de clé. Sept contrôles natifs rejettent les tempos non finis ou les tempos de fichier non positifs, hors du domaine de comparaison valide.

Six cas supplémentaires ouvrent une archive GNFA et un WAVE synthétiques puis comparent le plan préparé et sa clé, en exécutant le scanner de tempo et le constructeur de job i386. Ils vérifient notamment le basename Unicode. Les 65 cas ELA025 sont réexécutés sur le nouveau build x86‑64 et gardent leurs empreintes. Trois objets Mach-O ARM64 ont des en-têtes `MH_OBJECT` vérifiés. [Rapports et limites](../evidence/ELA033/verification.json)

Ghidra sélectionne 31 fonctions, dont 11 nouvelles, soit 683 fonctions distinctes analysées. L’archive comprend aussi l’exploration du contrôleur pour la suite ; ces routines de file/éviction/notification ne sont pas encore portées. Le C décompilé reste indicatif, notamment pour les blocs partagés et les constructions PIC ; les instructions et les résultats exécutés font référence. [Analyse C/ASM](ELA033-original-render-cache-decompiled.zip)

## Reproduction

```sh
python3 scripts/build_planar_sum_probe.py --kind render-cache-key --output work/RenderCacheKeyProbe
python3 scripts/compare_original_render_cache_key.py reference/Elastik.i386 work/RenderCacheKeyProbe \
  --output work/render-cache-key.json
python3 scripts/build_planar_sum_probe.py --kind program-samples --output work/ProgramSamplesProbe
python3 scripts/compare_original_sample_cache_key_plan.py reference/Elastik.i386 work/ProgramSamplesProbe \
  --output work/prepared-cache-key.json
```

Le comparateur accepte les builds ARM64 et ASan+UBSan en options pour comparer les mêmes résultats i386 aux trois programmes. Le rejeu utilise seulement la bibliothèque standard de Python et le programme natif :

```sh
python3 scripts/replay_saved_render_cache_key.py evidence/ELA033/render-cache-key-host.json \
  work/RenderCacheKeyProbe --platform local --output work/render-cache-key-replay.json
```

La suite concerne les travaux en attente/en cours, la publication des résultats et les notifications `renderingReady`, puis le remplacement du fichier dans le mapping. Le DSP classique d’ELA032 est inchangé. Aucun AU installable, aucun service macOS ni rappel de projet Logic/Live n’est validé.
