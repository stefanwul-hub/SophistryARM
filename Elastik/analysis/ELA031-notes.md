# ELA031 — processeur classique en flux, rapports fixes

30 décembre 2026. L’installateur à nouveau fourni correspond exactement à la référence : SHA-256 `e72aa430ddb833de7e50d4157962caf45d8f75da105d68969cfad5a0b56c6939`. Le binaire i386 garde le SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`. Le blocage signalé dans ELA030 est levé. Le ZIP original et son payload restent privés.

## Chemin porté

[ElasticClassicStream](../src/OriginalElasticStream.h) possède le cœur spectral ELA029 et un rééchantillonneur ELA027 par canal. Il reprend le choix de fenêtre, les trois modes de qualité, la quantification paire du pas de sortie, les besoins d’entrée, le décalage initial, la compaction des tampons et la fin de flux. Le stéréo passe par le traitement mid/side d’origine, avec les deux groupements float32 distincts utilisés selon la présence du rééchantillonnage. L’API native conserve les entrées `const` ; l’original modifie puis restaure temporairement les entrées stéréo lors du rééchantillonnage.

La fréquence sélectionne une fenêtre de 1 024 à 16 384 trames ; le mode de qualité 1 la double. Les seuils de produit durée × hauteur sont comparés en double comme dans l’i386, puis le pas est tronqué et rendu pair. L’API accepte une hauteur 1/4..4 et un produit 0,1..10. Elle initialise un flux à rapports fixes et rejette les configurations invalides avant de remplacer le flux existant.

Les interfaces des blocs spectraux acceptent désormais un pas de sortie strictement inférieur à la fenêtre. La limite précédente à la demi-fenêtre excluait certains rapports du wrapper original. Les opérations de calcul restent inchangées ; les anciens corpus sont rejoués.

## Comparaison à l’original

La sonde exécute le vrai constructeur `0x2910a0`, le réglage initial `0x2906f4`, les besoins d’entrée `0x290622`, les deux ajouts d’entrée `0x28f270`/`0x28f8d6`, le traitement `0x2915f2`, la copie de sortie `0x29015a` et la vidange partielle `0x2906b6`. Les rééchantillonneurs, les cinq étapes spectrales et les FFT s’exécutent depuis leurs instructions originales. Aucun spectre ou résultat DSP n’est fourni au banc. Les liaisons hôtes sont l’allocation, les copies mémoire, les fonctions mathématiques et `Gestalt('ppcf') = 0`, qui laisse le vrai répartiteur choisir le chemin portable.

Les **23 séquences / 1 495 appels / 369 260 valeurs PCM produites / 295 317 872 octets comparés** concordent bit à bit sur les trois builds. Les états du wrapper, des rééchantillonneurs et du cœur, les entrées/sorties en attente et les gardes des sorties non prêtes sont comparés. Les cas couvrent silence et zéros signés, impulsions, signaux numériques déterministes, entrées fragmentées, rapports de hauteur extrêmes, seuils de tempo, trois modes de qualité, blocs 1/257/511/512/4096 et vidanges partielles.

Le cas de blocs d’une trame nécessite 1028 appels. Une première limite de 100 appels dans le banc était insuffisante ; la borne dérive maintenant de la sortie tamponnée et de la longueur de fin de flux. Ce changement du banc n’a nécessité aucune modification du DSP.

Les **24 configurations initiales** concordent aussi sur les trois builds, aux huit valeurs situées autour des seuils de fréquence et pour les trois qualités, jusqu’à une fenêtre de 32 768. Dix-neuf contrôles natifs vérifient les rejets et la conservation de l’état. Le rejeu ELA029 repasse ses 36 séquences, quatre séquences supplémentaires et treize rejets sur x86‑64. Le corpus de 27 séquences de trames ELA028 est réexécuté avec l’i386 et conserve ses empreintes.

Trois objets Mach-O ARM64 ont des en-têtes `MH_OBJECT` vérifiés. Ghidra sélectionne neuf fonctions, dont trois nouvelles, soit 668 fonctions distinctes analysées. Les bornes sans FDE sont vérifiées par parcours des instructions. [Rapports](../evidence/ELA031) · [Vérification et limites](../evidence/ELA031/verification.json) · [C/ASM décompilés](ELA031-original-elastic-stream-decompiled.zip)

## Reproduction

```sh
python3 scripts/build_planar_sum_probe.py --kind elastic-stream --output work/ElasticStreamProbe
python3 scripts/compare_original_elastic_stream.py reference/Elastik.i386 work/ElasticStreamProbe \
  --platform local --output work/elastic-stream.json
```

Les options `--arm64-probe`, `--qemu`, `--arm64-output`, `--sanitized-probe` et `--sanitized-output` permettent de comparer plusieurs builds aux mêmes résultats d’une seule exécution i386 par fixture. Les sources communes des entrées sont dans `scripts/elastic_stream_fixtures.py`. Les rapports conservent les tailles et l’ordre des appels pour un rejeu sans l’original :

```sh
python3 scripts/replay_saved_elastic_stream.py evidence/ELA031/elastic-stream-host.json \
  work/ElasticStreamProbe --platform local --output work/elastic-stream-replay.json
python3 scripts/validate_elastic_stream_configurations.py reference/Elastik.i386 work/ElasticStreamProbe \
  --output work/elastic-configurations.json
```

## Suite

La fabrique `0x22f910` sélectionne le classique pour les sélecteurs 2 et 3, via `0x27f65a`, avec les qualités 0 et 1. Le prochain raccordement relie ces sélecteurs à la boucle hors ligne ELA026 et vérifie le rendu complet puis sa relecture dans une voix. Les autres sélecteurs, le mode de phase alternatif, les changements à chaud, le multicanal au-delà du stéréo et les interfaces hôtes restent hors du périmètre de ce checkpoint. Aucune exécution macOS, aucun AU installable et aucun rappel de projet Logic/Live ne sont validés.
