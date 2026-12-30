# ELA036 — politique du cache de rendu

30 décembre 2026. Référence i386 Elastik 1.5.2.3, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

## Comportement porté

[OriginalRenderCache](../src/OriginalRenderCache.h) reproduit la préparation du chemin (`0x79ab8`), la canonicalisation et le prédicat de cache (`0x79cf2`, `0x79e7e`), les recherches (`0x79c54`, `0x79d76`, `0x7a4e0`), les compteurs d’utilisation (`0x79ec4`, `0x79faa`), la somme des métadonnées (`0x79dd8`), la publication (`0x7b158`), le quota (`0x7a3aa`) et le nettoyage partagé (`0x7a0b4`). La fabrique de métadonnées `0x1c5c30` fixe le chemin, la taille et la date capturée.

Le préfixe de la racine est retiré sans exiger une frontière de dossier : avec `/cache`, `/cacheSibling/A` devient `Sibling/A`. Les préfixes Unicode testés restent distincts ; les helpers de parent conservent leurs comparaisons sur l’octet bas des unités UTF‑16 d’ELA033. La préparation retire un seul slash initial, demande l’ajout au chemin racine au service GN, puis vérifie/crée le parent. Un échec de création est exposé par une absence de résultat à la frontière native.

Une recherche exige une métadonnée puis un fichier présent ; elle peut encore échouer à l’ouverture. Elle ne nettoie pas une métadonnée périmée et ne change pas sa date. Un compteur est indexé par le chemin complet. Sa présence protège le fichier, même si sa valeur vaut zéro. Incrément et décrément conservent le bouclage signé 32 bits original ; un décrément vers une valeur inférieure à 1 retire l’entrée.

Le nettoyage travaille sur un snapshot trié fourni par le runtime. Il écarte les chemins utilisés et les dates absentes, puis conserve les fichiers dont la date capturée est strictement plus récente que `maintenant - 120 secondes`. La borne de deux minutes est inclusive pour une suppression. Le quota est enregistré dans la préférence avant le nettoyage. Une suppression échouée garde métadonnée et comptabilité.

## Particularités comptables conservées

La publication observe deux fois la taille : une fois pour la métadonnée, puis une fois pour le compteur global en MiB. Remplacer une métadonnée existante ajoute la nouvelle taille au compteur sans retirer l’ancienne. La somme calculée des métadonnées et le compteur global peuvent donc diverger.

Lorsqu’un fichier existe, sa suppression retire sa taille courante convertie en MiB, même si elle diffère de la taille capturée. Lorsqu’il a déjà disparu, la branche originale retire directement le nombre d’octets capturé du compteur exprimé en MiB. Par exemple, une métadonnée de 1 048 576 octets avec un compteur initial de 1 MiB peut laisser ce compteur à −1 048 575 après nettoyage d’un fichier manquant. Ce comportement est comparé à l’i386 et conservé ; il ne s’agit pas d’une correction de quota.

Les branches non ordonnées sont également conservées : une publication avec un compteur NaN évite son appel au nettoyage ; un nettoyage explicite avec ce compteur obtient/trie le snapshot mais n’inspecte aucun fichier. Une différence de date NaN franchit le test `JA` de l’original. Les cas finis usuels restent le domaine prévu des services d’horloge et de fichiers.

## Frontières et vérification

`RenderCacheRuntime` fournit les dictionnaires, leurs snapshots et le tri GN ; `RenderCachePlatform` fournit les chemins, prédicats, tailles/dates, suppression, ouverture, horloge et préférence. Les appels sont sérialisés ; ces callbacks ne lèvent pas d’exception et ne réentrent pas dans le cache. Les échantillons retournés sont initialisés et possédés. Les tables doivent rester cohérentes et leur propriétaire vivre au moins aussi longtemps que le contrôleur. La comptabilité initiale est fournie au constructeur ; le chargement de l’index persistant reste à intégrer.

Le banc exécute les vrais corps i386 des treize fonctions de politique/fabrique, les accesseurs de métadonnées et les routines de préfixe. Il exécute tout le nettoyage partagé, y compris les blocs rejoints par saut terminal depuis la publication et le setter de quota. GN, dates/horloge, chemins/I/O, préférence et livraison de l’exception de répertoire restent liés. Le tri est fourni aux deux côtés : dates capturées croissantes, dates absentes à la fin, égalités stables ; les snapshots utilisent trois ordres explicites. Le vrai hachage/itérateur GN, son comparateur de dates et son `qsort` ne sont pas exécutés par cette liaison de tri.

Les **89 séquences / 1 023 transitions / 1 599 événements / 963 892 octets par plateforme** concordent sur x86‑64, ARM64/QEMU et ASan+UBSan. Elles couvrent préfixes et chemins Unicode, création du parent et échec, publication répétée, tailles relues/modifiées/signées, quota exact/négatif, seuil d’âge, dates absentes/non finies, compteur absent/zéro/multiple/débordé, fichiers absents, échecs de suppression/ouverture et mélanges déterministes. Seize contrôles natifs rejettent services manquants et textes contenant NUL avant mutation. [Rapport complet](../evidence/ELA036/verification.json)

## Raccordement au renderer classique

Le build `cached-classic-render` ajoute le cache à la chaîne ELA035. L’[adaptateur de test](../tests/RenderCacheIntegration.h) expose le PCM possédé sous un marqueur de fichier en mémoire, avec tailles simulées depuis les trames/canaux ; il n’écrit pas le format de fichier original sur disque. Le plan traverse le manque du cache, la file, le moteur classique, la publication des métadonnées, `renderingReady`, la recherche/ouverture native du cache et le mapping. Le remplacement acquiert le compteur d’usage. Le second accès retire/rétablit cet usage et réutilise le résultat sans second rendu.

Les **16 rendus / 12 relectures / 335 868 octets** gardent les empreintes du vrai DSP et de la voix i386 archivées en ELA032, sur les trois configurations. Le DSP i386 n’est pas réexécuté dans ce rejeu ; la politique du cache i386 est exécutée séparément durant ELA036. Les DSP et le worker existants restent inchangés. Un objet Mach-O ARM64 `MH_OBJECT` compile.

Vingt-deux fonctions sont sélectionnées dans l’[archive C/ASM](ELA036-original-render-cache-decompiled.zip), dont treize nouvelles, soit 699 fonctions distinctes analysées. Quatre petits accesseurs sans plage unwind ont des bornes de 11/14/11/11 octets vérifiées par instructions. Le C décompilé reste indicatif pour les blocs partagés et les tests non ordonnés ; les instructions et les résultats exécutés font référence.

## Reproduction

```sh
python3 scripts/build_planar_sum_probe.py --kind render-cache --output work/RenderCacheProbe
python3 scripts/compare_original_render_cache.py reference/Elastik.i386 work/RenderCacheProbe \
  --output work/render-cache.json
python3 scripts/build_planar_sum_probe.py --kind cached-classic-render --output work/CachedClassicRenderProbe
python3 scripts/replay_saved_classic_sample_render.py evidence/ELA032/classic-render-host.json \
  work/CachedClassicRenderProbe --platform local-through-render-cache --output work/cached-classic-render.json
```

Le comparateur accepte les options ARM64 et ASan+UBSan. Le rejeu du cache utilise uniquement la bibliothèque standard de Python et le programme compilé :

```sh
python3 scripts/replay_saved_render_cache.py evidence/ELA036/render-cache-host.json \
  work/RenderCacheProbe --platform local --output work/render-cache-replay.json
```

La suite concrète concerne le format des fichiers de cache, les services natifs de fichiers et l’index persistant, les tables/tri GN et les événements/clients, puis les vraies banques, les voix actives, les autres processeurs et l’AU. Aucun fichier réel du cache n’est lu, écrit ou supprimé par ces bancs. Aucun AU installable, exécution macOS ou rappel de projet Logic/Live n’est validé.
